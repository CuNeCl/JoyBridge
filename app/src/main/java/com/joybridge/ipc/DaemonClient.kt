package com.joybridge.ipc

import android.net.LocalSocket
import android.net.LocalSocketAddress
import com.joybridge.domain.model.CalibrationResponse
import com.joybridge.domain.model.ControllerDeviceDto
import com.joybridge.domain.model.DaemonStatus
import com.joybridge.domain.model.DeviceListResponse
import com.joybridge.domain.model.DiagnosticsReportDto
import com.joybridge.domain.model.HeartbeatAck
import com.joybridge.domain.model.InputStateDto
import com.joybridge.domain.model.LogEntryDto
import com.joybridge.domain.model.LogsResponse
import com.joybridge.domain.model.ProfileDto
import com.joybridge.domain.model.RawEventDto
import com.joybridge.domain.model.RawEventsResponse
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicLong

/**
 * 与 joybridge-daemon 的 Unix Domain Socket（抽象命名空间）客户端。
 * 单连接多路复用：请求/响应按 id 匹配，事件推送到 SharedFlow。
 * 连接管理线程安全：旧读线程不会误清理新建立的连接；心跳超时主动断开以便上层重连恢复。
 */
class DaemonClient(
    private val socketName: String = ProtocolConstants.DEFAULT_SOCKET_NAME,
) {
    private val connectionLock = Any()
    @Volatile
    private var socket: LocalSocket? = null
    @Volatile
    private var input: InputStream? = null
    @Volatile
    private var output: OutputStream? = null
    private val writeLock = Any()
    private val pending = ConcurrentHashMap<Long, CompletableDeferred<IpcFrame.Response>>()
    private val nextId = AtomicLong(1)

    private val _events = MutableSharedFlow<DaemonEvent>(extraBufferCapacity = 256)
    val events: SharedFlow<DaemonEvent> = _events
    private val _connected = MutableStateFlow(false)
    val connected: StateFlow<Boolean> = _connected

    @Volatile
    private var closed = true

    @Volatile
    private var readerThread: Thread? = null

    fun connect(): Boolean {
        synchronized(connectionLock) {
            disconnectLocked()
            return try {
                val localSocket = LocalSocket()
                localSocket.connect(LocalSocketAddress(socketName, LocalSocketAddress.Namespace.ABSTRACT))
                val localInput = localSocket.inputStream
                val localOutput = localSocket.outputStream
                socket = localSocket
                input = localInput
                output = localOutput
                closed = false
                _connected.value = true
                startReader(localSocket, localInput)
                true
            } catch (e: Exception) {
                disconnectLocked()
                false
            }
        }
    }

    fun disconnect() {
        val current: LocalSocket?
        val thread: Thread?
        synchronized(connectionLock) {
            closed = true
            current = socket
            socket = null
            input = null
            output = null
            thread = readerThread
            readerThread = null
        }
        try {
            current?.close()
        } catch (_: Exception) {
        }
        if (thread != null && thread !== Thread.currentThread()) {
            try {
                thread.join(300)
            } catch (_: InterruptedException) {
            }
        }
        failPending("IPC_FAILED", "连接已断开")
        _connected.value = false
    }

    private fun disconnectLocked() {
        closed = true
        val current = socket
        socket = null
        input = null
        output = null
        val thread = readerThread
        readerThread = null
        try {
            current?.close()
        } catch (_: Exception) {
        }
        // 注意：持有 connectionLock 时不 join 读线程，避免与读线程收尾逻辑互锁
        if (thread != null && thread !== Thread.currentThread()) {
            thread.interrupt()
        }
        failPending("IPC_FAILED", "连接已断开")
        _connected.value = false
    }

    private fun startReader(localSocket: LocalSocket, localInput: InputStream) {
        val thread = Thread({
            val buffer = ByteArray(8192)
            var pendingBytes = ByteArray(0)
            try {
                while (!closed && socket === localSocket) {
                    val n = localInput.read(buffer)
                    if (n < 0) break
                    if (n == 0) continue
                    val combined = ByteArray(pendingBytes.size + n)
                    System.arraycopy(pendingBytes, 0, combined, 0, pendingBytes.size)
                    System.arraycopy(buffer, 0, combined, pendingBytes.size, n)
                    val (frames, rest) = IpcCodec.extractFrames(combined)
                    pendingBytes = rest
                    for (frame in frames) {
                        dispatch(frame)
                    }
                }
            } catch (_: Exception) {
                // 连接关闭或协议错误
            } finally {
                handleDisconnected(localSocket)
            }
        }, "joybridge-ipc-reader")
        thread.isDaemon = true
        readerThread = thread
        thread.start()
    }

    private fun dispatch(frame: IpcFrame) {
        when (frame) {
            is IpcFrame.Response -> {
                pending.remove(frame.id)?.complete(frame)
            }
            is IpcFrame.Event -> {
                _events.tryEmit(DaemonJson.parseEvent(frame.event, frame.data))
            }
        }
    }

    /** 只清理仍然属于该连接的旧 socket，防止旧读线程收尾时误伤新建立的连接。 */
    private fun handleDisconnected(expectedSocket: LocalSocket) {
        if (socket !== expectedSocket) {
            return
        }
        val wasConnected = _connected.value
        _connected.value = false
        try {
            expectedSocket.close()
        } catch (_: Exception) {
        }
        if (socket === expectedSocket) {
            socket = null
            input = null
            output = null
        }
        failPending("IPC_FAILED", "与后台服务的连接已断开")
        if (wasConnected) {
            _events.tryEmit(DaemonEvent.EngineError("IPC_FAILED", "与后台服务的连接已断开"))
        }
    }

    private fun failPending(code: String, message: String) {
        val keys = pending.keys.toList()
        for (key in keys) {
            pending.remove(key)?.completeExceptionally(DaemonIpcException(code, message))
        }
    }

    suspend fun request(command: String, data: JsonObject = buildJsonObject { }, timeoutMs: Long = 3000): Result<JsonObject> =
        withContext(Dispatchers.IO) {
            if (!_connected.value) {
                return@withContext Result.failure(DaemonIpcException("IPC_FAILED", "尚未连接到后台服务"))
            }
            if (command !in ProtocolConstants.COMMANDS) {
                return@withContext Result.failure(DaemonIpcException("INVALID_ARGUMENT", "不支持的指令: $command"))
            }
            val id = nextId.getAndIncrement()
            val deferred = CompletableDeferred<IpcFrame.Response>()
            pending[id] = deferred
            try {
                val frame = IpcCodec.encodeRequest(command, id, data)
                synchronized(writeLock) {
                    val out = output ?: throw DaemonIpcException("IPC_FAILED", "连接已关闭")
                    out.write(frame)
                    out.flush()
                }
            } catch (e: Exception) {
                pending.remove(id)
                disconnect()
                return@withContext Result.failure(DaemonIpcException("IPC_FAILED", e.message ?: "发送请求失败"))
            }
            val response = try {
                withTimeoutOrNull(timeoutMs) { deferred.await() }
            } catch (e: Exception) {
                pending.remove(id)
                return@withContext Result.failure(DaemonIpcException("IPC_FAILED", e.message ?: "等待响应失败"))
            }
            pending.remove(id)
            if (response == null) {
                return@withContext Result.failure(DaemonIpcException("TIMEOUT", "等待后台服务响应超时"))
            }
            if (response.ok) {
                Result.success(response.data)
            } else {
                Result.failure(DaemonIpcException(response.errorCode ?: "INTERNAL_ERROR", response.errorMessage ?: "后台服务返回错误"))
            }
        }

    suspend fun ping(): Result<JsonObject> = request("PING", timeoutMs = 1500)

    /**
     * 发送带会话归属的心跳。心跳超时说明连接可能已半开或阻塞，主动断开以触发上层恢复重连。
     * 注意：Daemon 返回 accepted=false（无活动映射）时仍为协议成功，由 HeartbeatManager 判定为失败。
     */
    suspend fun heartbeat(
        sessionId: String,
        sequence: Long,
        heartbeatType: String = "SERVICE_OWNER",
        resetSequence: Boolean = false,
    ): Result<HeartbeatAck> {
        val result = request(
            "HEARTBEAT",
            buildJsonObject {
                put("sessionId", sessionId)
                put("sequence", sequence)
                put("heartbeatType", heartbeatType)
                put("resetSequence", resetSequence)
            },
            timeoutMs = 1500,
        )
        if (result.isFailure && (result.exceptionOrNull() as? DaemonIpcException)?.code == "TIMEOUT") {
            disconnect()
        }
        return result.mapCatching { DaemonJson.json.decodeFromJsonElement(HeartbeatAck.serializer(), it) }
    }

    suspend fun subscribeEvents(): Result<Unit> = request("SUBSCRIBE_EVENTS").map { }

    suspend fun getStatus(): Result<DaemonStatus> =
        request("GET_STATUS").mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }

    suspend fun listDevices(): Result<DeviceListResponse> =
        request("LIST_DEVICES").mapCatching { DaemonJson.json.decodeFromJsonElement(DeviceListResponse.serializer(), it) }

    suspend fun startMapping(
        observe: Boolean,
        exclusive: Boolean,
        leaseMs: Long = 45_000,
        sessionId: String? = null,
    ): Result<DaemonStatus> =
        request(
            "START_MAPPING",
            buildJsonObject {
                put("observe", observe)
                put("exclusive", exclusive)
                put("leaseMs", leaseMs)
                if (!sessionId.isNullOrBlank()) {
                    put("sessionId", sessionId)
                }
                put("heartbeatType", "SERVICE_OWNER")
            },
        ).mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }

    suspend fun stopMapping(): Result<DaemonStatus> =
        request("STOP_MAPPING").mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }

    suspend fun emergencyStop(): Result<DaemonStatus> =
        request("EMERGENCY_STOP").mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }

    suspend fun selectDevice(groupId: String): Result<DaemonStatus> =
        request("SELECT_DEVICE", buildJsonObject { put("groupId", groupId) })
            .mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }

    suspend fun loadProfile(profile: ProfileDto, save: Boolean = false): Result<DaemonStatus> {
        val profileJson = DaemonJson.json.encodeToJsonElement(ProfileDto.serializer(), profile) as JsonObject
        return request(
            if (save) "SAVE_PROFILE" else "LOAD_PROFILE",
            buildJsonObject { put("profile", profileJson) },
        ).mapCatching { DaemonJson.json.decodeFromJsonElement(DaemonStatus.serializer(), it) }
    }

    suspend fun setSensitivity(value: Float): Result<JsonObject> =
        request("SET_SENSITIVITY", buildJsonObject { put("value", value) })

    suspend fun setDeadzone(value: Float): Result<JsonObject> =
        request("SET_DEADZONE", buildJsonObject { put("value", value) })

    suspend fun startCalibration(): Result<JsonObject> = request("START_CALIBRATION")

    suspend fun stopCalibration(): Result<CalibrationResponse> =
        request("STOP_CALIBRATION").mapCatching {
            DaemonJson.json.decodeFromJsonElement(CalibrationResponse.serializer(), it)
        }

    suspend fun getDiagnostics(): Result<DiagnosticsReportDto> =
        request("GET_DIAGNOSTICS", timeoutMs = 5000).mapCatching {
            DaemonJson.json.decodeFromJsonElement(DiagnosticsReportDto.serializer(), it)
        }

    suspend fun getLogs(limit: Int = 100): Result<List<LogEntryDto>> =
        request("GET_LOGS", buildJsonObject { put("limit", limit) }).mapCatching { obj ->
            DaemonJson.json.decodeFromJsonElement(LogsResponse.serializer(), obj).entries
        }

    suspend fun getInputState(): Result<InputStateDto> =
        request("GET_INPUT_STATE").mapCatching { DaemonJson.json.decodeFromJsonElement(InputStateDto.serializer(), it) }

    suspend fun getRawEvents(limit: Int = 50): Result<List<RawEventDto>> =
        request("GET_RAW_EVENTS", buildJsonObject { put("limit", limit) }).mapCatching { obj ->
            DaemonJson.json.decodeFromJsonElement(RawEventsResponse.serializer(), obj).events
        }

    suspend fun shutdown(): Result<JsonObject> = request("SHUTDOWN", timeoutMs = 2000)
}

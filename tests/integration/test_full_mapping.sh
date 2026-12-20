#!/system/bin/sh
# JoyBridge 端到端映射集成测试：
# 手柄 X 键(BTN_NORTH=307) -> 虚拟键盘 KEY_ENTER（使用 desktop_control 配置）
# 前置条件: root、已部署 joybridge-daemon 与 joybridge-ctl、已连接一个手柄、配置已推送
set -u
BASE=${BASE:-/data/local/tmp/joybridge}
CTL=${CTL:-$BASE/bin/joybridge-ctl}
DAEMON=${DAEMON:-$BASE/bin/joybridge-daemon}
PROFILE=${PROFILE:-/data/local/tmp/joybridge/desktop_control.json}
SOCK=joybridge-daemon-v1
LOG=/data/local/tmp/jb_kb_test.log

fail() { echo "FAIL: $1"; exit 1; }

[ -x "$CTL" ] || fail "缺少 joybridge-ctl: $CTL"
[ -f "$PROFILE" ] || fail "缺少配置: $PROFILE"

# 发现手柄 event 节点（Xiaomi Joystick / 常见手柄名称）
CTRL_EVENT=$(getevent -pl 2>/dev/null | awk '/add device/{dev=$4} /name:/{if ($0 ~ /Joystick|Gamepad|Controller|Xbox|Game Controller/) {print dev; exit}}')
[ -n "$CTRL_EVENT" ] || fail "未找到手柄输入设备"

# 启动 daemon（如果未运行）
STARTED_DAEMON=0
if ! "$CTL" ping >/dev/null 2>&1; then
  [ -x "$DAEMON" ] || fail "Daemon 未运行且缺少可执行文件: $DAEMON"
  (cd "$BASE" && nohup "$DAEMON" --daemon --socket "$SOCK" --allow-uid 0,2000 --state-dir "$BASE" > "$BASE/daemon.log" 2>&1 < /dev/null &)
  STARTED_DAEMON=1
  sleep 1
fi
"$CTL" ping >/dev/null 2>&1 || fail "Daemon 未运行"
# 若已有映射在运行（例如 App 启动的服务），先停止以确保从干净状态开始
"$CTL" stop >/dev/null 2>&1
sleep 0.2

cleanup() {
  if [ "$STARTED_DAEMON" = "1" ]; then
    "$CTL" shutdown >/dev/null 2>&1
    sleep 0.6
  fi
}

"$CTL" load-profile "$PROFILE" >/dev/null || fail "加载配置失败"
"$CTL" start --lease-ms 30000 >/dev/null || fail "开始映射失败（普通映射必须成功建立 EVIOCGRAB 独占）"
ISO=$("$CTL" isolation 2>/dev/null)
echo "$ISO" | grep -q '"mode": "EXCLUSIVE"' || { cleanup; fail "映射未使用 EXCLUSIVE 独占模式"; }
echo "$ISO" | grep -q '"state": "ACTIVE"' || { cleanup; fail "独占输入未激活"; }
sleep 0.5

KB_EVENT=$(getevent -pl 2>/dev/null | awk '/add device/{dev=$4} /name:/{if ($0 ~ /JoyBridge Virtual Keyboard/) {print dev; exit}}')
if [ -z "$KB_EVENT" ]; then
  "$CTL" stop >/dev/null 2>&1
  fail "未找到 JoyBridge Virtual Keyboard 节点"
fi

rm -f "$LOG"
(timeout 4 getevent -lt "$KB_EVENT" > "$LOG" 2>&1 &)
sleep 0.5
# 注入 X 键（BTN_NORTH=0x133=307）按下/释放
sendevent "$CTRL_EVENT" 1 307 1
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.25
sendevent "$CTRL_EVENT" 1 307 0
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.6
"$CTL" stop >/dev/null

grep -q "KEY_ENTER" "$LOG" || { cleanup; fail "虚拟键盘未输出 KEY_ENTER（日志: $(cat "$LOG")）"; }
grep -q "KEY_ENTER *DOWN" "$LOG" || { cleanup; fail "缺少 KEY_ENTER DOWN"; }
grep -q "KEY_ENTER *UP" "$LOG" || { cleanup; fail "缺少 KEY_ENTER UP"; }
cleanup
echo "PASS: 手柄 X 键 -> 虚拟键盘 KEY_ENTER 端到端映射成功"
exit 0

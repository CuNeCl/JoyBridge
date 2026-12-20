#!/system/bin/sh
# JoyBridge 独占输入有效性集成测试（需 root、已部署 daemon/ctl、已连接手柄、支持 sendevent 注入）
# 验证：
# 1. 普通映射启动后 inputIsolation.mode=EXCLUSIVE 且 state=ACTIVE，目标控制器节点 GRABBED；
# 2. 映射运行期间，第二个独立 evdev 客户端（getevent，模拟 Android）收不到实体手柄原始事件；
# 3. 映射后的虚拟键盘输出正常；
# 4. 停止映射后，第二个客户端重新收到实体手柄原始事件（原生功能恢复）。
set -u
BASE=${BASE:-/data/local/tmp/joybridge}
CTL=${CTL:-$BASE/bin/joybridge-ctl}
DAEMON=${DAEMON:-$BASE/bin/joybridge-daemon}
PROFILE=${PROFILE:-/data/local/tmp/joybridge/desktop_control.json}
SOCK=joybridge-daemon-v1
RAW_LOG=/data/local/tmp/jb_raw_second.log
VKB_LOG=/data/local/tmp/jb_vkb.log

fail() { echo "FAIL: $1"; exit 1; }

[ -x "$CTL" ] || fail "缺少 joybridge-ctl: $CTL"
[ -f "$PROFILE" ] || fail "缺少配置: $PROFILE"

CTRL_EVENT=$(getevent -pl 2>/dev/null | awk '/add device/{dev=$4} /name:/{if ($0 ~ /Joystick|Gamepad|Controller|Xbox|Game Controller/) {print dev; exit}}')
[ -n "$CTRL_EVENT" ] || fail "未找到手柄输入设备"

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
  "$CTL" stop >/dev/null 2>&1
  if [ "$STARTED_DAEMON" = "1" ]; then
    "$CTL" shutdown >/dev/null 2>&1
    sleep 0.6
  fi
}

"$CTL" load-profile "$PROFILE" >/dev/null || { cleanup; fail "加载配置失败"; }
"$CTL" start --lease-ms 30000 >/dev/null || { cleanup; fail "开始映射失败（独占建立失败）"; }

ISO=$("$CTL" isolation 2>/dev/null)
echo "$ISO" | grep -q '"mode": "EXCLUSIVE"' || { cleanup; fail "未使用 EXCLUSIVE 独占模式"; }
echo "$ISO" | grep -q '"state": "ACTIVE"' || { cleanup; fail "独占状态不是 ACTIVE"; }
echo "$ISO" | grep -q "\"path\": \"$CTRL_EVENT\"" || { cleanup; fail "独占节点不包含 $CTRL_EVENT"; }
echo "$ISO" | grep -q '"grabbed": true' || { cleanup; fail "目标节点未被 GRABBED"; }

KB_EVENT=$(getevent -pl 2>/dev/null | awk '/add device/{dev=$4} /name:/{if ($0 ~ /JoyBridge Virtual Keyboard/) {print dev; exit}}')
[ -n "$KB_EVENT" ] || { cleanup; fail "未找到虚拟键盘节点"; }

rm -f "$RAW_LOG" "$VKB_LOG"
(timeout 3 getevent -lt "$CTRL_EVENT" > "$RAW_LOG" 2>&1 &)
(timeout 3 getevent -lt "$KB_EVENT" > "$VKB_LOG" 2>&1 &)
sleep 0.5
# 注入 X 键（BTN_NORTH=307）：映射为虚拟键盘 KEY_ENTER
sendevent "$CTRL_EVENT" 1 307 1
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.25
sendevent "$CTRL_EVENT" 1 307 0
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.6

grep -q "KEY_ENTER" "$VKB_LOG" || { cleanup; fail "虚拟键盘未输出 KEY_ENTER"; }
if grep -q "EV_KEY" "$RAW_LOG"; then
  cleanup
  fail "独占期间第二个 evdev 客户端仍收到实体手柄原始事件: $(cat "$RAW_LOG")"
fi
echo "PASS: 独占期间实体手柄原始事件被屏蔽，虚拟键盘映射输出正常"

# 停止映射后原始输入应恢复
"$CTL" stop >/dev/null
sleep 0.4
rm -f "$RAW_LOG"
(timeout 2 getevent -lt "$CTRL_EVENT" > "$RAW_LOG" 2>&1 &)
sleep 0.4
sendevent "$CTRL_EVENT" 1 307 1
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.25
sendevent "$CTRL_EVENT" 1 307 0
sendevent "$CTRL_EVENT" 0 0 0
sleep 0.5
grep -q "EV_KEY" "$RAW_LOG" || { cleanup; fail "停止映射后第二个客户端仍未收到原始事件（EVIOCGRAB 未释放）"; }
echo "PASS: 停止映射后实体手柄原生输入恢复"
cleanup
exit 0

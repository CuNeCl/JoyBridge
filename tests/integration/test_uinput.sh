#!/system/bin/sh
# JoyBridge uinput 虚拟键盘/鼠标创建集成测试（需 root + 内核支持 uinput）
set -u
DAEMON=${DAEMON:-/data/local/tmp/joybridge/bin/joybridge-daemon}

fail() { echo "FAIL: $1"; exit 1; }

[ -x "$DAEMON" ] || fail "缺少 daemon 可执行文件: $DAEMON"

OUT=$("$DAEMON" --self-test 2>&1)
CODE=$?
echo "$OUT"
[ "$CODE" -eq 0 ] || fail "self-test 退出码 $CODE"
echo "$OUT" | grep -q "self-test OK" || fail "未输出 self-test OK"
echo "PASS: uinput 虚拟键盘与虚拟鼠标可创建并销毁"
exit 0

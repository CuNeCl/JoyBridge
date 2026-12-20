#!/system/bin/sh
# JoyBridge Android 原生按键集成测试（需 root、已部署 daemon/ctl/pad、虚拟测试手柄能力）
# 验证：
# 1. 物理设备发出的 Android 原生按键（KEY_BACK / KEY_VOLUMEUP）在未配置映射时被捕获并透传到虚拟键盘（保持原生行为）；
# 2. 配置 android_key 来源映射后：ANDROID_BACK -> SPACE、ANDROID_HOME -> ENTER（不再透传原按键）；
#    同一配置中未映射的 ANDROID_MENU 仍然透传为 KEY_MENU。
set -u
BASE=${BASE:-/data/local/tmp/joybridge}
CTL=${CTL:-$BASE/bin/joybridge-ctl}
DAEMON=${DAEMON:-$BASE/bin/joybridge-daemon}
PAD=${PAD:-$BASE/bin/joybridge-pad}
PASS_PROFILE=${PASS_PROFILE:-$BASE/android_keys_passthrough.json}
MAP_PROFILE=${MAP_PROFILE:-$BASE/android_keys_source_map.json}
SOCK=joybridge-daemon-v1
VK_LOG1=/data/local/tmp/jb_android_keys_pass.log
VK_LOG2=/data/local/tmp/jb_android_keys_map.log
PAD_LOG=/data/local/tmp/jb_pad.log

fail() { echo "FAIL: $1"; exit 1; }

[ -x "$CTL" ] || fail "缺少 joybridge-ctl: $CTL"
[ -x "$PAD" ] || fail "缺少 joybridge-pad: $PAD"
[ -f "$PASS_PROFILE" ] || fail "缺少配置: $PASS_PROFILE"
[ -f "$MAP_PROFILE" ] || fail "缺少配置: $MAP_PROFILE"

STARTED_DAEMON=0
if ! "$CTL" ping >/dev/null 2>&1; then
  [ -x "$DAEMON" ] || fail "Daemon 未运行且缺少可执行文件: $DAEMON"
  (cd "$BASE" && nohup "$DAEMON" --daemon --socket "$SOCK" --allow-uid 0,2000 --state-dir "$BASE" > "$BASE/daemon.log" 2>&1 < /dev/null &)
  STARTED_DAEMON=1
  sleep 1
fi
"$CTL" ping >/dev/null 2>&1 || fail "Daemon 未运行"
"$CTL" stop >/dev/null 2>&1
sleep 0.2

cleanup() {
  "$CTL" stop >/dev/null 2>&1
  if [ "$STARTED_DAEMON" = "1" ]; then
    "$CTL" shutdown >/dev/null 2>&1
    sleep 0.6
  fi
}

# 时间表（毫秒:键码:值）：
# 3.5s KEY_BACK(158) 按下/松开；4.3s KEY_VOLUMEUP(115) 按下/松开（透传阶段）
# 8.5s KEY_BACK(158)；9.5s KEY_HOMEPAGE(172)；10.5s KEY_MENU(139)（映射阶段）
rm -f "$PAD_LOG" "$VK_LOG1" "$VK_LOG2"
"$PAD" --duration 14 \
  --emit 3500:158:1 --emit 3650:158:0 \
  --emit 4300:115:1 --emit 4450:115:0 \
  --emit 8500:158:1 --emit 8650:158:0 \
  --emit 9500:172:1 --emit 9650:172:0 \
  --emit 10500:139:1 --emit 10650:139:0 > "$PAD_LOG" 2>&1 &
PAD_PID=$!
sleep 1.2

# 发现虚拟测试手柄的 ControllerGroupId
GROUP_ID=""
for i in 1 2 3 4 5 6 7 8; do
  # nlohmann::json 按 key 字母序输出，groupId 与 name 之间隔着 isActive/isSelected 等字段
  GROUP_ID=$("$CTL" input-groups 2>/dev/null | grep -B8 '"name": "JB Test Remote"' | grep '"groupId"' | head -n 1 | sed 's/.*"groupId": "\([^"]*\)".*/\1/')
  [ -n "$GROUP_ID" ] && break
  sleep 0.4
done
[ -n "$GROUP_ID" ] || { kill $PAD_PID 2>/dev/null; cleanup; fail "未发现虚拟测试手柄 JB Test Remote"; }
echo "发现测试手柄组: $GROUP_ID"
"$CTL" select-device "$GROUP_ID" >/dev/null || { kill $PAD_PID 2>/dev/null; cleanup; fail "选择测试手柄失败"; }

VK_EVENT=$(getevent -pl 2>/dev/null | awk '/add device/{dev=$4} /name:/{if ($0 ~ /JoyBridge Virtual Keyboard/) {print dev; exit}}')
[ -n "$VK_EVENT" ] || { kill $PAD_PID 2>/dev/null; cleanup; fail "未找到虚拟键盘节点"; }

# ---------- 阶段一：透传（未配置 Android 按键映射） ----------
"$CTL" load-profile "$PASS_PROFILE" >/dev/null || { kill $PAD_PID 2>/dev/null; cleanup; fail "加载透传配置失败"; }
"$CTL" start --lease-ms 60000 >/dev/null || { kill $PAD_PID 2>/dev/null; cleanup; fail "开始映射失败（透传阶段）"; }
(timeout 4 getevent -lt "$VK_EVENT" > "$VK_LOG1" 2>&1 &)
sleep 4.2
grep -q "KEY_BACK *DOWN" "$VK_LOG1" || { kill $PAD_PID 2>/dev/null; cleanup; fail "透传阶段虚拟键盘未输出 KEY_BACK（日志: $(cat "$VK_LOG1")）"; }
grep -q "KEY_VOLUMEUP *DOWN" "$VK_LOG1" || { kill $PAD_PID 2>/dev/null; cleanup; fail "透传阶段虚拟键盘未输出 KEY_VOLUMEUP"; }
echo "PASS: 未映射 Android 原生按键（KEY_BACK/KEY_VOLUMEUP）被捕获并透传"

# ---------- 阶段二：自定义 android_key 来源映射 + 混合透传 ----------
"$CTL" stop >/dev/null 2>&1
sleep 0.2
"$CTL" load-profile "$MAP_PROFILE" >/dev/null || { kill $PAD_PID 2>/dev/null; cleanup; fail "加载来源映射配置失败"; }
"$CTL" start --lease-ms 60000 >/dev/null || { kill $PAD_PID 2>/dev/null; cleanup; fail "开始映射失败（映射阶段）"; }
(timeout 6 getevent -lt "$VK_EVENT" > "$VK_LOG2" 2>&1 &)
sleep 6.5
grep -q "KEY_SPACE *DOWN" "$VK_LOG2" || { kill $PAD_PID 2>/dev/null; cleanup; fail "ANDROID_BACK 未按配置映射为 KEY_SPACE（日志: $(cat "$VK_LOG2")）"; }
grep -q "KEY_ENTER *DOWN" "$VK_LOG2" || { kill $PAD_PID 2>/dev/null; cleanup; fail "ANDROID_HOME 未按配置映射为 KEY_ENTER"; }
grep -q "KEY_MENU *DOWN" "$VK_LOG2" || { kill $PAD_PID 2>/dev/null; cleanup; fail "未映射的 ANDROID_MENU 未透传为 KEY_MENU"; }
if grep -q "KEY_BACK" "$VK_LOG2"; then
  kill $PAD_PID 2>/dev/null; cleanup
  fail "已映射的 ANDROID_BACK 不应再透传 KEY_BACK（日志: $(cat "$VK_LOG2")）"
fi
if grep -q "KEY_HOMEPAGE" "$VK_LOG2"; then
  kill $PAD_PID 2>/dev/null; cleanup
  fail "已映射的 ANDROID_HOME 不应再透传 KEY_HOMEPAGE"
fi
echo "PASS: android_key 来源映射（BACK->SPACE, HOME->ENTER）生效且未映射的 MENU 继续透传"

"$CTL" stop >/dev/null 2>&1
wait $PAD_PID 2>/dev/null
cleanup
exit 0

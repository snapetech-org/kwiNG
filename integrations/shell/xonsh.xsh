# SPDX-License-Identifier: MIT
# Review and paste in an interactive Xonsh session without OSC 133 hooks.
if not __xonsh__.env.get("XONSH_INTERACTIVE", False):
    print("kwiNG Command Timeline setup must run in an interactive Xonsh session.")
elif not globals().get("__KWI_TIMELINE_XONSH", False):
    from xonsh.events import events
    import sys

    def __kwi_timeline_escape_command(command):
        pieces = []
        for character in command:
            code = ord(character)
            if character == "\\":
                pieces.append("\\\\")
            elif character == ";":
                pieces.append("\\x3b")
            elif code <= 0x20 or code == 0x7f:
                pieces.extend(f"\\x{byte:02x}" for byte in character.encode("utf-8"))
            else:
                pieces.append(character)
        return "".join(pieces)

    def __kwi_timeline_precommand(cmd, **_):
        encoded = __kwi_timeline_escape_command(cmd.rstrip("\r\n"))
        sys.stdout.write(f"\x1b]633;E;{encoded}\x07\x1b]133;C\x07")
        sys.stdout.flush()

    def __kwi_timeline_postcommand(rtn, **_):
        try:
            status = int(rtn)
        except (TypeError, ValueError):
            status = -1
        suffix = f";{status}" if 0 <= status <= 255 else ""
        sys.stdout.write(f"\x1b]133;D{suffix}\x07")
        sys.stdout.flush()

    def __kwi_timeline_pre_prompt(**_):
        sys.stdout.write("\x1b]133;A\x07")
        sys.stdout.flush()

    events.on_precommand(__kwi_timeline_precommand)
    events.on_postcommand(__kwi_timeline_postcommand)
    events.on_pre_prompt(__kwi_timeline_pre_prompt)
    __KWI_TIMELINE_XONSH = True

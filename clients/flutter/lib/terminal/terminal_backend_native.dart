import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_pty2/flutter_pty2.dart';
import 'package:kwing/terminal/terminal_backend.dart';

TerminalBackend createBackend() => const _LocalPtyBackend();

class _LocalPtyBackend implements TerminalBackend {
  const _LocalPtyBackend();

  @override
  String get label => 'Local shell';

  @override
  Future<TerminalSession> open({
    required int columns,
    required int rows,
  }) async {
    final platform = Platform.operatingSystem;
    if (platform == 'ios') {
      throw UnsupportedError(
        'iOS apps cannot start local shell processes. Remote sessions are needed.',
      );
    }

    final shell = _shellFor(platform);
    if (shell == null) {
      throw UnsupportedError(
        'Local shells are not enabled for this platform. Use a remote session.',
      );
    }

    final session = await Pty.spawn(
      PtySpawnOptions(
        executable: shell.executable,
        arguments: shell.arguments,
        size: PtySize(columns: columns, rows: rows),
      ),
    );
    return _PtyTerminalSession(session);
  }

  _Shell? _shellFor(String platform) {
    switch (platform) {
      case 'android':
        return const _Shell('/system/bin/sh');
      case 'linux':
        final preferred = Platform.environment['SHELL'];
        if (preferred != null && File(preferred).existsSync()) {
          return _Shell(preferred, const ['-l']);
        }
        if (File('/bin/bash').existsSync()) {
          return const _Shell('/bin/bash', ['-l']);
        }
        return const _Shell('/bin/sh');
      case 'macos':
        final preferred = Platform.environment['SHELL'];
        if (preferred != null && File(preferred).existsSync()) {
          return _Shell(preferred, const ['-l']);
        }
        return const _Shell('/bin/zsh', ['-l']);
      case 'windows':
        final commandProcessor = Platform.environment['COMSPEC'];
        return _Shell(commandProcessor ?? r'C:\Windows\System32\cmd.exe');
      default:
        return null;
    }
  }
}

class _Shell {
  const _Shell(this.executable, [this.arguments = const []]);

  final String executable;
  final List<String> arguments;
}

class _PtyTerminalSession implements TerminalSession {
  const _PtyTerminalSession(this._session);

  final PtySession _session;

  @override
  Stream<Uint8List> get output => _session.output;

  @override
  Future<void> write(Uint8List bytes) => _session.input.write(bytes);

  @override
  void resize(int columns, int rows) {
    _session.resize(PtySize(columns: columns, rows: rows));
  }

  @override
  Future<void> close() => _session.close();
}

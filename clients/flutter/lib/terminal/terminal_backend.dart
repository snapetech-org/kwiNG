import 'dart:typed_data';

import 'terminal_backend_stub.dart'
    if (dart.library.io) 'terminal_backend_native.dart'
    as platform;

abstract interface class TerminalSession {
  Stream<Uint8List> get output;

  Future<void> write(Uint8List bytes);

  void resize(int columns, int rows);

  Future<void> close();
}

abstract interface class TerminalBackend {
  String get label;

  Future<TerminalSession> open({required int columns, required int rows});
}

TerminalBackend createTerminalBackend() => createPlatformTerminalBackend();

TerminalBackend createPlatformTerminalBackend() => platform.createBackend();

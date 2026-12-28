import 'package:kwing/terminal/terminal_backend.dart';

TerminalBackend createBackend() => const _UnavailableBackend(
  'Browser builds need a remote terminal connection.',
);

class _UnavailableBackend implements TerminalBackend {
  const _UnavailableBackend(this.label);

  @override
  final String label;

  @override
  Future<TerminalSession> open({required int columns, required int rows}) {
    throw UnsupportedError(label);
  }
}

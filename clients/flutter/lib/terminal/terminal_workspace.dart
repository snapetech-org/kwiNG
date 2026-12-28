import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:xterm_plus/xterm_plus.dart';

import 'ssh_backend.dart';
import 'terminal_backend.dart';

class TerminalWorkspace extends StatefulWidget {
  const TerminalWorkspace({super.key});

  @override
  State<TerminalWorkspace> createState() => _TerminalWorkspaceState();
}

class _TerminalWorkspaceState extends State<TerminalWorkspace> {
  late Terminal _terminal;
  late TerminalController _controller;
  final TerminalBackend _backend = createTerminalBackend();
  TerminalBackend get _currentBackend => _activeBackend ?? _backend;
  TerminalBackend? _activeBackend;
  TerminalSession? _session;
  StreamSubscription<String>? _outputSubscription;
  String? _message;
  bool _starting = false;
  bool _closed = false;

  @override
  void initState() {
    super.initState();
    _resetTerminal();
    WidgetsBinding.instance.addPostFrameCallback((_) => _startSession());
  }

  void _resetTerminal() {
    _terminal = Terminal(maxLines: 10000);
    _controller = TerminalController();
    _terminal.onOutput = (data) {
      final session = _session;
      if (session != null) {
        unawaited(
          _writeToSession(session, Uint8List.fromList(utf8.encode(data))),
        );
      }
    };
    _terminal.onResize = (columns, rows, pixelWidth, pixelHeight) {
      _session?.resize(columns, rows);
    };
  }

  Future<void> _startSession({TerminalBackend? backend}) async {
    if (_starting || !mounted) return;
    final selectedBackend = backend ?? _backend;
    setState(() {
      _starting = true;
      _message = null;
      _activeBackend = selectedBackend;
    });
    await _closeSession();
    _resetTerminal();

    try {
      final session = await selectedBackend.open(columns: 80, rows: 24);
      if (!mounted) {
        await session.close();
        return;
      }
      _session = session;
      _outputSubscription = session.output
          .cast<List<int>>()
          .transform(const Utf8Decoder(allowMalformed: true))
          .listen(
            _terminal.write,
            onError: (Object error) {
              if (mounted) {
                setState(() => _message = 'Terminal output failed: $error');
              }
            },
            onDone: () {
              if (mounted) setState(() => _closed = true);
            },
          );
    } on Object catch (error) {
      _message = error is UnsupportedError
          ? error.message.toString()
          : error.toString();
    } finally {
      if (mounted) {
        setState(() {
          _starting = false;
          _closed = false;
        });
      }
    }
  }

  Future<void> _connectSsh() async {
    final details = await showDialog<SshConnectionDetails>(
      context: context,
      builder: (context) => const _SshConnectionDialog(),
    );
    if (details == null || !mounted) return;
    await _startSession(
      backend: SshTerminalBackend(
        details: details,
        verifyUnknownHost: _confirmUnknownHost,
      ),
    );
  }

  Future<bool> _confirmUnknownHost({
    required String host,
    required int port,
    required String keyType,
    required String fingerprint,
  }) async {
    if (!mounted) return false;
    return await showDialog<bool>(
          context: context,
          builder: (context) => AlertDialog(
            icon: const Icon(Icons.verified_user_outlined),
            title: const Text('Verify SSH host identity'),
            content: SelectableText(
              'The server has not been trusted on this device. Confirm its '
              'fingerprint through a separate trusted channel before accepting.\n\n'
              '$host:$port\n$keyType\n$fingerprint',
            ),
            actions: [
              TextButton(
                onPressed: () => Navigator.pop(context, false),
                child: const Text('Cancel'),
              ),
              FilledButton(
                onPressed: () => Navigator.pop(context, true),
                child: const Text('Trust this key'),
              ),
            ],
          ),
        ) ??
        false;
  }

  Future<void> _closeSession() async {
    await _outputSubscription?.cancel();
    _outputSubscription = null;
    final session = _session;
    _session = null;
    if (session != null) await session.close();
  }

  Future<void> _writeToSession(TerminalSession session, Uint8List bytes) async {
    try {
      await session.write(bytes);
    } on Object catch (error) {
      if (mounted) setState(() => _message = 'Terminal input failed: $error');
    }
  }

  @override
  void dispose() {
    unawaited(_closeSession());
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final wide = MediaQuery.sizeOf(context).width >= 760;
    return Scaffold(
      appBar: AppBar(
        titleSpacing: wide ? 24 : 16,
        title: const Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Image(
              image: AssetImage('assets/kwing-mark.png'),
              width: 26,
              height: 26,
              filterQuality: FilterQuality.high,
            ),
            SizedBox(width: 10),
            Text('KwiNG'),
          ],
        ),
        actions: [
          if (wide)
            Padding(
              padding: const EdgeInsets.only(right: 16),
              child: Center(child: _ConnectionBadge(label: _statusLabel)),
            ),
          IconButton(
            tooltip: _session == null ? 'Start terminal' : 'Restart terminal',
            onPressed: _starting ? null : _startSession,
            icon: _starting
                ? const SizedBox.square(
                    dimension: 18,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  )
                : const Icon(Icons.add_box_outlined),
          ),
          IconButton(
            tooltip: 'Connect to SSH host',
            onPressed: _starting ? null : _connectSsh,
            icon: const Icon(Icons.cloud_outlined),
          ),
          const SizedBox(width: 8),
        ],
      ),
      body: Column(
        children: [
          if (!wide)
            Padding(
              padding: const EdgeInsets.fromLTRB(16, 0, 16, 12),
              child: Align(
                alignment: Alignment.centerLeft,
                child: _ConnectionBadge(label: _statusLabel),
              ),
            ),
          Expanded(
            child: Padding(
              padding: EdgeInsets.fromLTRB(wide ? 18 : 8, 0, wide ? 18 : 8, 8),
              child: DecoratedBox(
                decoration: BoxDecoration(
                  color: const Color(0xff0b0d11),
                  borderRadius: BorderRadius.circular(12),
                  border: Border.all(color: const Color(0xff292d37)),
                ),
                child: ClipRRect(
                  borderRadius: BorderRadius.circular(12),
                  child: _session == null
                      ? _EmptyTerminal(
                          starting: _starting,
                          message: _message,
                          onRetry: _startSession,
                        )
                      : TerminalView(
                          _terminal,
                          controller: _controller,
                          autofocus: true,
                          padding: const EdgeInsets.all(14),
                          textStyle: const TerminalStyle(fontSize: 14),
                          theme: TerminalThemes.defaultTheme,
                        ),
                ),
              ),
            ),
          ),
          _StatusBar(
            backend: _currentBackend.label,
            closed: _closed,
            onInterrupt: _session == null
                ? null
                : () => unawaited(
                    _writeToSession(
                      _session!,
                      Uint8List.fromList(utf8.encode('\x03')),
                    ),
                  ),
          ),
        ],
      ),
    );
  }

  String get _statusLabel {
    if (_starting) return 'Starting';
    if (_closed) return 'Exited';
    if (_session != null) return 'Connected';
    return 'Unavailable';
  }
}

class _ConnectionBadge extends StatelessWidget {
  const _ConnectionBadge({required this.label});

  final String label;

  @override
  Widget build(BuildContext context) {
    final connected = label == 'Connected';
    final color = connected ? const Color(0xff76d7a1) : const Color(0xffe4b86a);
    return DecoratedBox(
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.10),
        borderRadius: BorderRadius.circular(20),
        border: Border.all(color: color.withValues(alpha: 0.28)),
      ),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(Icons.circle, size: 8, color: color),
            const SizedBox(width: 7),
            Text(label, style: TextStyle(fontSize: 12, color: color)),
          ],
        ),
      ),
    );
  }
}

class _EmptyTerminal extends StatelessWidget {
  const _EmptyTerminal({
    required this.starting,
    required this.message,
    required this.onRetry,
  });

  final bool starting;
  final String? message;
  final VoidCallback onRetry;

  @override
  Widget build(BuildContext context) {
    return Center(
      child: ConstrainedBox(
        constraints: const BoxConstraints(maxWidth: 460),
        child: Padding(
          padding: const EdgeInsets.all(28),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              Icon(
                message == null ? Icons.terminal : Icons.link_off,
                size: 38,
                color: const Color(0xff8c9bb7),
              ),
              const SizedBox(height: 18),
              Text(
                starting ? 'Starting local shell…' : 'No terminal session',
                style: Theme.of(context).textTheme.titleLarge,
                textAlign: TextAlign.center,
              ),
              if (message != null) ...[
                const SizedBox(height: 10),
                Text(
                  message!,
                  style: Theme.of(context).textTheme.bodyMedium
                      ?.copyWith(color: const Color(0xffa8afbd)),
                  textAlign: TextAlign.center,
                ),
                const SizedBox(height: 18),
                FilledButton.tonalIcon(
                  onPressed: onRetry,
                  icon: const Icon(Icons.refresh),
                  label: const Text('Try again'),
                ),
              ],
            ],
          ),
        ),
      ),
    );
  }
}

class _StatusBar extends StatelessWidget {
  const _StatusBar({
    required this.backend,
    required this.closed,
    required this.onInterrupt,
  });

  final String backend;
  final bool closed;
  final VoidCallback? onInterrupt;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 40,
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 20),
        child: Row(
          children: [
            Icon(
              Icons.circle,
              size: 7,
              color: onInterrupt == null
                  ? const Color(0xff737b89)
                  : const Color(0xff76d7a1),
            ),
            const SizedBox(width: 8),
            Text(
              closed ? '$backend exited' : backend,
              style: const TextStyle(color: Color(0xffa8afbd), fontSize: 12),
            ),
            const Spacer(),
            TextButton.icon(
              onPressed: onInterrupt,
              icon: const Icon(Icons.stop_circle_outlined, size: 16),
              label: const Text('Interrupt'),
            ),
          ],
        ),
      ),
    );
  }
}

class _SshConnectionDialog extends StatefulWidget {
  const _SshConnectionDialog();

  @override
  State<_SshConnectionDialog> createState() => _SshConnectionDialogState();
}

class _SshConnectionDialogState extends State<_SshConnectionDialog> {
  final _formKey = GlobalKey<FormState>();
  final _host = TextEditingController();
  final _username = TextEditingController();
  final _port = TextEditingController(text: '22');
  final _password = TextEditingController();
  final _gateway = TextEditingController();

  @override
  void dispose() {
    _host.dispose();
    _username.dispose();
    _port.dispose();
    _password.dispose();
    _gateway.dispose();
    super.dispose();
  }

  void _connect() {
    if (!_formKey.currentState!.validate()) return;
    Navigator.of(context).pop(
      SshConnectionDetails(
        host: _host.text.trim(),
        port: int.parse(_port.text),
        username: _username.text.trim(),
        password: _password.text,
        webSocketGateway: kIsWeb ? _gateway.text.trim() : null,
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return AlertDialog(
      icon: const Icon(Icons.cloud_outlined),
      title: const Text('Connect over SSH'),
      content: SizedBox(
        width: 440,
        child: Form(
          key: _formKey,
          child: SingleChildScrollView(
            child: Column(
              mainAxisSize: MainAxisSize.min,
              children: [
                _field(
                  _host,
                  'Host',
                  hint: 'server.example.net',
                  validator: _validateHost,
                ),
                const SizedBox(height: 10),
                Row(
                  children: [
                    Expanded(child: _field(_username, 'Username')),
                    const SizedBox(width: 10),
                    SizedBox(
                      width: 100,
                      child: _field(
                        _port,
                        'Port',
                        keyboardType: TextInputType.number,
                        validator: _validatePort,
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 10),
                _field(
                  _password,
                  'Password',
                  obscureText: true,
                  validator: (value) => value == null || value.isEmpty
                      ? 'Enter the SSH password.'
                      : null,
                ),
                if (kIsWeb) ...[
                  const SizedBox(height: 10),
                  _field(
                    _gateway,
                    'Secure WebSocket gateway',
                    hint: 'wss://gateway.example.net/ssh',
                    validator: _validateGateway,
                  ),
                  const SizedBox(height: 8),
                  const Text(
                    'The gateway must forward binary WebSocket frames to this '
                    'host and port. Use a gateway you control or trust.',
                    style: TextStyle(fontSize: 12, color: Color(0xffa8afbd)),
                  ),
                ],
              ],
            ),
          ),
        ),
      ),
      actions: [
        TextButton(
          onPressed: () => Navigator.pop(context),
          child: const Text('Cancel'),
        ),
        FilledButton.icon(
          onPressed: _connect,
          icon: const Icon(Icons.link),
          label: const Text('Connect'),
        ),
      ],
    );
  }

  Widget _field(
    TextEditingController controller,
    String label, {
    String? hint,
    bool obscureText = false,
    TextInputType? keyboardType,
    String? Function(String?)? validator,
  }) {
    return TextFormField(
      controller: controller,
      decoration: InputDecoration(labelText: label, hintText: hint),
      obscureText: obscureText,
      keyboardType: keyboardType,
      validator:
          validator ??
          (value) => value == null || value.trim().isEmpty
              ? 'Enter ${label.toLowerCase()}.'
              : null,
      autofillHints: label == 'Username'
          ? const [AutofillHints.username]
          : null,
    );
  }

  String? _validateGateway(String? value) {
    if (value == null || value.trim().isEmpty) {
      return 'Enter a secure WebSocket gateway.';
    }
    final uri = Uri.tryParse(value.trim());
    if (uri == null ||
        !uri.hasAuthority ||
        (uri.scheme != 'wss' &&
            !(uri.scheme == 'ws' &&
                (uri.host == 'localhost' || uri.host == '127.0.0.1')))) {
      return 'Use wss://, or ws://localhost for local development.';
    }
    return null;
  }

  String? _validateHost(String? value) {
    if (value == null || value.trim().isEmpty) return 'Enter a host name.';
    if (value.trim().contains(RegExp(r'\s'))) {
      return 'Enter a host name or IP address without spaces.';
    }
    return null;
  }

  String? _validatePort(String? value) {
    final port = int.tryParse(value ?? '');
    if (port == null || port < 1 || port > 65535) {
      return 'Use a port from 1 to 65535.';
    }
    return null;
  }
}

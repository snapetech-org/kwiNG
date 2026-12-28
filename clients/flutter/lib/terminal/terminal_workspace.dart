import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:xterm_plus/xterm_plus.dart';

import 'ssh_backend.dart';
import 'terminal_backend.dart';
import 'workspace_dialogs.dart';

class TerminalWorkspace extends StatefulWidget {
  const TerminalWorkspace({super.key, this.localBackend});

  final TerminalBackend? localBackend;

  @override
  State<TerminalWorkspace> createState() => _TerminalWorkspaceState();
}

class _TerminalWorkspaceState extends State<TerminalWorkspace> {
  late final _backend = widget.localBackend ?? createTerminalBackend();
  bool get _localAvailable =>
      widget.localBackend != null ||
      (!kIsWeb &&
          defaultTargetPlatform != TargetPlatform.iOS &&
          defaultTargetPlatform != TargetPlatform.fuchsia);
  final _terminalFocus = FocusNode(debugLabel: 'Terminal');
  final _actionsFocus = FocusNode(debugLabel: 'Terminal actions');
  final _controller = TerminalController();
  Terminal _terminal = Terminal(maxLines: 10000);
  TerminalSession? _session;
  StreamSubscription<String>? _outputSubscription;
  String _source = '';
  String? _pending;
  String? _message;
  bool _closed = false;
  int _bells = 0;
  double _fontSize = 14;
  bool get _starting => _pending != null;
  bool get _canSend => _session != null && !_closed && !_starting;

  @override
  void initState() {
    super.initState();
    if (_localAvailable) {
      WidgetsBinding.instance.addPostFrameCallback(
        (_) => _startSession(_backend),
      );
    }
  }

  void _notice(String text) {
    if (mounted) setState(() => _message = text);
  }

  bool _current(TerminalSession? session) =>
      mounted && session == _session && _canSend;

  Future<void> _startSession(TerminalBackend backend) async {
    if (!mounted || _starting) return;
    final previous = _session;
    if (previous != null) {
      final replace = await confirmTerminalAction(
        context,
        title: 'Replace terminal?',
        explanation:
            'Opening ${backend.label} will close $_source and discard its output. '
            'Running jobs may stop. Copy any output you need first.',
        accept: 'Replace terminal',
      );
      if (!replace || !mounted || previous != _session || _starting) return;
    }
    setState(() {
      _pending = backend.label;
      _message = null;
    });
    try {
      // Keep the old session and its scrollback until the new connection succeeds.
      final session = await backend.open(columns: 80, rows: 24);
      if (!mounted) {
        await session.close();
        return;
      }
      final oldSubscription = _outputSubscription;
      _session = session;
      _controller.clearSelection();
      _source = backend.label;
      _closed = false;
      _bells = 0;
      _pending = null;
      final terminal = Terminal(
        maxLines: 10000,
        onOutput: (text) => _write(session, text),
        onResize: (columns, rows, _, _) {
          if (_current(session)) session.resize(columns, rows);
        },
        onBell: () {
          if (mounted && session == _session) setState(() => _bells++);
        },
      );
      _terminal = terminal;
      _outputSubscription = session.output
          .cast<List<int>>()
          .transform(const Utf8Decoder(allowMalformed: true))
          .listen(
            terminal.write,
            onError: (Object error) {
              if (mounted && session == _session) {
                _notice(
                  'Terminal output failed. Review the connection and reconnect. $error',
                );
              }
            },
            onDone: () {
              if (mounted && session == _session) {
                setState(() => _closed = true);
              }
            },
          );
      unawaited(_release(previous, oldSubscription));
      if (MediaQuery.navigationModeOf(context) == NavigationMode.directional) {
        _actionsFocus.requestFocus();
      }
    } on Object catch (error) {
      if (mounted) {
        _message = 'Could not open ${backend.label}. $error';
      }
    } finally {
      if (mounted) setState(() => _pending = null);
    }
  }

  Future<void> _release(
    TerminalSession? session,
    StreamSubscription<String>? subscription,
  ) async {
    try {
      // Some transports complete stream cancellation only after the PTY closes.
      await Future.wait<void>([
        if (subscription != null) subscription.cancel(),
        if (session != null) session.close(),
      ]);
    } on Object {
      _notice(
        'Could not finish closing the previous session. Check for running jobs.',
      );
    }
  }

  Future<void> _write(TerminalSession? session, String text) async {
    if (session == null || !_current(session)) return;
    try {
      await session.write(Uint8List.fromList(utf8.encode(text)));
    } on Object {
      if (_current(session)) {
        _notice('Input failed. Check the session before sending again.');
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
      SshTerminalBackend(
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
    return confirmTerminalAction(
      context,
      title: 'Verify SSH host identity',
      explanation: 'Confirm the fingerprint with the server administrator through a separate trusted channel. Trust saves this key on this device.',
      details: '$host:$port\n$keyType\n$fingerprint',
      accept: 'Trust this key',
    );
  }

  Future<void> _copy() async {
    final selection = _controller.selection;
    if (selection == null) {
      _notice('Select text first or use Review output to find and copy lines.');
      return;
    }
    final original = _session;
    try {
      final text = _terminal.buffer.getText(selection);
      await Clipboard.setData(ClipboardData(text: text));
      if (original == _session) _notice('Selection copied.');
    } on Object {
      if (original == _session) {
        _notice('Copy failed. Check clipboard access and try again.');
      }
    }
  }

  Future<void> _paste([String? supplied]) async {
    final original = _session;
    if (!_canSend) return;
    final String? text;
    try {
      text = supplied ?? (await Clipboard.getData(Clipboard.kTextPlain))?.text;
    } on Object {
      if (_current(original)) {
        _notice('Paste failed. Check clipboard access and try again.');
      }
      return;
    }
    if (!mounted || !_current(original)) return;
    if (text == null || text.isEmpty) {
      _notice('The clipboard contains no text.');
      return;
    }
    if (text.contains(RegExp(r'[\x00-\x1F\x7F-\x9F\u2028\u2029]')) ||
        text.length > 1024) {
      final accepted = await confirmTerminalAction(
        context,
        title: 'Review paste',
        explanation:
            'Paste ${text.length} characters into $_source? Newlines or control characters may run commands immediately. Only paste text you trust.',
        accept: 'Paste',
      );
      if (!accepted || !_current(original)) return;
    }
    _terminal.paste(text);
    _controller.clearSelection();
  }

  Future<void> _inputLine() async {
    final original = _session;
    final line = await showDialog<String>(
      context: context,
      builder: (_) => InputLine(source: _source),
    );
    if (line == null || !mounted) return;
    if (!_current(original)) {
      _notice('The session is no longer available. Nothing was sent.');
      return;
    }
    await _write(original, '$line\r');
  }

  void _review() {
    final terminal = _terminal;
    Navigator.of(context).push<void>(
      MaterialPageRoute<void>(
        builder: (_) =>
            OutputReview(source: _source, snapshot: terminal.buffer.getText),
      ),
    );
  }

  void _help() {
    showDialog<void>(
      context: context,
      builder: (_) => WorkspaceHelp(localAvailable: _localAvailable),
    );
  }

  KeyEventResult _key(FocusNode node, KeyEvent event) {
    final keyboard = HardwareKeyboard.instance;
    final key = event.logicalKey;
    final apple =
        defaultTargetPlatform == TargetPlatform.iOS ||
        defaultTargetPlatform == TargetPlatform.macOS;
    final ctrl =
        keyboard.isControlPressed &&
        !keyboard.isAltPressed &&
        !keyboard.isMetaPressed;
    final chord = ctrl && keyboard.isShiftPressed;
    final command =
        apple &&
        keyboard.isMetaPressed &&
        !keyboard.isAltPressed &&
        !keyboard.isControlPressed;
    final VoidCallback? action;
    if ((chord && key == LogicalKeyboardKey.f6) ||
        key == LogicalKeyboardKey.select ||
        key == LogicalKeyboardKey.gameButtonB ||
        key == LogicalKeyboardKey.contextMenu) {
      action = _actions;
    } else if (chord && key == LogicalKeyboardKey.f1) {
      action = _help;
    } else if (((command || (!apple && chord)) &&
            key == LogicalKeyboardKey.keyC) ||
        (!apple && ctrl && key == LogicalKeyboardKey.insert)) {
      action = _copy;
    } else if (((command || (!apple && ctrl)) &&
            key == LogicalKeyboardKey.keyV) ||
        (!apple &&
            keyboard.isShiftPressed &&
            key == LogicalKeyboardKey.insert)) {
      action = _paste;
    } else {
      action = null;
    }
    if (action == null) return KeyEventResult.ignored;
    if (event is KeyDownEvent) action();
    return KeyEventResult.handled;
  }

  @override
  void dispose() {
    unawaited(_release(_session, _outputSubscription));
    _controller.dispose();
    _terminalFocus.dispose();
    _actionsFocus.dispose();
    super.dispose();
  }

  Future<void> _actions() async {
    final original = _session;
    final action = await showDialog<VoidCallback>(
      context: context,
      builder: (context) {
        Widget item(
          IconData icon,
          String label,
          VoidCallback? action, {
          bool autofocus = false,
        }) {
          return ListTile(
            autofocus: autofocus,
            enabled: action != null,
            leading: Icon(icon),
            title: Text(label),
            onTap: action == null ? null : () => Navigator.pop(context, action),
          );
        }

        return AlertDialog(
          scrollable: true,
          title: const Text('Terminal actions'),
          contentPadding: const EdgeInsets.fromLTRB(8, 8, 8, 0),
          content: SizedBox(
            width: 420,
            child: Column(
              mainAxisSize: MainAxisSize.min,
              children: [
                if (_session != null) ...[
                  item(
                    Icons.article_outlined,
                    'Review output',
                    _review,
                    autofocus: true,
                  ),
                  item(Icons.copy, 'Copy selection', _copy),
                  if (_canSend) ...[
                    item(Icons.keyboard, 'Input line', _inputLine),
                    item(Icons.paste, 'Paste from clipboard', _paste),
                    item(
                      Icons.keyboard_return,
                      'Send Enter',
                      () => _write(original, '\r'),
                    ),
                    item(
                      Icons.keyboard_tab,
                      'Send Tab',
                      () => _write(original, '\t'),
                    ),
                    item(
                      Icons.keyboard_hide,
                      'Send Escape',
                      () => _write(original, '\x1b'),
                    ),
                    item(
                      Icons.stop_circle_outlined,
                      'Interrupt (Ctrl+C)',
                      () => _write(original, '\x03'),
                    ),
                    item(
                      Icons.terminal,
                      'Focus terminal',
                      _terminalFocus.requestFocus,
                    ),
                  ],
                  item(
                    Icons.text_increase,
                    'Larger terminal text',
                    _fontSize >= 30
                        ? null
                        : () => setState(() => _fontSize += 2),
                  ),
                  item(
                    Icons.text_decrease,
                    'Smaller terminal text',
                    _fontSize <= 10
                        ? null
                        : () => setState(() => _fontSize -= 2),
                  ),
                  item(
                    Icons.format_clear,
                    'Reset terminal text size',
                    () => setState(() => _fontSize = 14),
                  ),
                ] else
                  const Text('Open a session to type or review output.'),
                if (!_starting) ...[
                  item(
                    Icons.cloud_outlined,
                    'Connect to SSH host',
                    _connectSsh,
                    autofocus: _session == null,
                  ),
                  if (_localAvailable)
                    item(
                      Icons.terminal,
                      _source == _backend.label
                          ? 'Restart local shell'
                          : 'Start local shell',
                      () => _startSession(_backend),
                    ),
                ],
                item(Icons.help_outline, 'Terminal help', _help),
              ],
            ),
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(context),
              child: const Text('Close'),
            ),
          ],
        );
      },
    );
    if (mounted && original == _session) action?.call();
  }

  String get _status {
    if (_starting) return 'Opening $_pending…';
    if (_session == null) return 'No terminal session';
    return _closed ? 'Exited · $_source' : 'Connected · $_source';
  }

  @override
  Widget build(BuildContext context) {
    final wide = MediaQuery.sizeOf(context).width >= 760;
    final compact =
        MediaQuery.sizeOf(context).width < 400 ||
        MediaQuery.textScalerOf(context).scale(14) > 20;
    return Scaffold(
      appBar: AppBar(
        titleSpacing: wide ? 24 : 8,
        title: Row(
          children: [
            const Image(
              image: AssetImage('assets/kwing-mark.png'),
              width: 26,
              height: 26,
              excludeFromSemantics: true,
            ),
            if (!compact) ...[
              const SizedBox(width: 10),
              const Flexible(child: Text('KwiNG')),
            ],
          ],
        ),
        actions: [
          if (_bells > 0)
            IconButton(
              tooltip: 'Acknowledge terminal bells ($_bells)',
              onPressed: () => setState(() => _bells = 0),
              icon: Semantics(
                liveRegion: true,
                label: 'Terminal bells: $_bells',
                child: ExcludeSemantics(
                  child: Badge.count(
                    count: _bells,
                    child: const Icon(Icons.notifications_active),
                  ),
                ),
              ),
            ),
          if (_session != null)
            IconButton(
              tooltip: 'Review output',
              onPressed: _review,
              icon: const Icon(Icons.article_outlined),
            ),
          if (!compact || _session == null)
            IconButton(
              tooltip: 'Connect to SSH host',
              onPressed: _starting ? null : _connectSsh,
              icon: const Icon(Icons.cloud_outlined),
            ),
          IconButton(
            tooltip: 'Terminal help',
            onPressed: _help,
            icon: const Icon(Icons.help_outline),
          ),
          IconButton(
            focusNode: _actionsFocus,
            tooltip: 'Terminal actions',
            onPressed: _actions,
            icon: const Icon(Icons.more_vert),
          ),
        ],
      ),
      body: SafeArea(
        child: LayoutBuilder(
          builder: (context, limits) {
            final tight = limits.maxHeight < 185;
            return Column(
              children: [
                if (_message != null)
                  ConstrainedBox(
                    constraints: BoxConstraints(
                      maxHeight: limits.maxHeight * .35,
                    ),
                    child: SingleChildScrollView(
                      padding: const EdgeInsets.symmetric(horizontal: 12),
                      child: Row(
                        children: [
                          Expanded(
                            child: Semantics(
                              liveRegion: true,
                              child: Text(_message!),
                            ),
                          ),
                          IconButton(
                            tooltip: 'Dismiss message',
                            onPressed: () => setState(() => _message = null),
                            icon: const Icon(Icons.close),
                          ),
                        ],
                      ),
                    ),
                  ),
                Expanded(
                  child: Padding(
                    padding: EdgeInsets.symmetric(horizontal: wide ? 18 : 8),
                    child: DecoratedBox(
                      decoration: BoxDecoration(
                        color: const Color(0xff0b0d11),
                        borderRadius: BorderRadius.circular(12),
                        border: Border.all(color: const Color(0xff535f75)),
                      ),
                      child: ClipRRect(
                        borderRadius: BorderRadius.circular(12),
                        child: _session == null
                            ? _empty()
                            : ListenableBuilder(
                                listenable: _terminalFocus,
                                builder: (context, child) => DecoratedBox(
                                  position: DecorationPosition.foreground,
                                  decoration: BoxDecoration(
                                    borderRadius: BorderRadius.circular(12),
                                    border: Border.all(
                                      color: _terminalFocus.hasFocus
                                          ? Theme.of(context)
                                                .colorScheme
                                                .primary
                                          : Colors.transparent,
                                      width: 2,
                                    ),
                                  ),
                                  child: child,
                                ),
                                child: Semantics(
                                  container: true,
                                  excludeSemantics: true,
                                  focusable: _canSend,
                                  label: 'Terminal. $_status',
                                  hint: 'Use Review output to read text. Ctrl+Shift+F6 opens Terminal actions.',
                                  onTap: _canSend
                                      ? _terminalFocus.requestFocus
                                      : null,
                                  child: TerminalView(
                                    _terminal,
                                    key: ObjectKey(_terminal),
                                    controller: _controller,
                                    focusNode: _terminalFocus,
                                    onKeyEvent: _key,
                                    onPaste: _canSend ? _paste : null,
                                    onPasteText: _canSend ? _paste : null,
                                    onCopied: () =>
                                        _notice('Selection copied.'),
                                    onCopyFailed: (_, _) => _notice(
                                      'Copy failed. Check clipboard access and try again.',
                                    ),
                                    enableSuggestions: false,
                                    autofocus:
                                        _canSend &&
                                        MediaQuery.navigationModeOf(context) !=
                                            NavigationMode.directional,
                                    readOnly: !_canSend,
                                    hideScrollBar: false,
                                    padding: EdgeInsets.all(tight ? 3 : 10),
                                    textStyle: TerminalStyle(
                                      fontSize: _fontSize,
                                    ),
                                  ),
                                ),
                              ),
                      ),
                    ),
                  ),
                ),
                ConstrainedBox(
                  constraints: BoxConstraints(
                    maxHeight: limits.maxHeight * .32,
                  ),
                  child: SingleChildScrollView(
                    padding: const EdgeInsets.symmetric(horizontal: 12),
                    child: Row(
                      children: [
                        Expanded(
                          child: Semantics(
                            liveRegion: true,
                            child: Text(
                              _status,
                              style: const TextStyle(fontSize: 14),
                            ),
                          ),
                        ),
                        if (_canSend && !tight) ...[
                          IconButton(
                            tooltip: 'Input line',
                            onPressed: _inputLine,
                            icon: const Icon(Icons.keyboard),
                          ),
                          IconButton(
                            tooltip: 'Interrupt (Ctrl+C)',
                            onPressed: () => _write(_session, '\x03'),
                            icon: const Icon(Icons.stop_circle_outlined),
                          ),
                        ],
                        if (_closed && !_starting)
                          IconButton(
                            tooltip: 'Open another session',
                            onPressed: _actions,
                            icon: const Icon(Icons.refresh),
                          ),
                      ],
                    ),
                  ),
                ),
              ],
            );
          },
        ),
      ),
    );
  }

  Widget _empty() {
    return Center(
      child: SingleChildScrollView(
        padding: const EdgeInsets.all(20),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            if (_starting)
              if (MediaQuery.disableAnimationsOf(context))
                const Icon(
                  Icons.hourglass_top,
                  semanticLabel: 'Opening session',
                )
              else
                const CircularProgressIndicator(
                  semanticsLabel: 'Opening session',
                )
            else ...[
              Text(
                _localAvailable
                    ? 'Choose a terminal'
                    : (kIsWeb
                          ? 'Use SSH with a secure WebSocket gateway in this browser.'
                          : 'Use SSH to connect to a remote shell on this device.'),
                textAlign: TextAlign.center,
              ),
              const SizedBox(height: 14),
              FilledButton.icon(
                autofocus: true,
                onPressed: _connectSsh,
                icon: const Icon(Icons.cloud_outlined),
                label: const Text('Connect over SSH'),
              ),
              if (_localAvailable)
                TextButton(
                  onPressed: () => _startSession(_backend),
                  child: const Text('Start local shell'),
                ),
            ],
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
  final _fields = <TextEditingController, GlobalKey<FormFieldState<String>>>{};
  final _focus = <TextEditingController, FocusNode>{};
  final _host = TextEditingController();
  final _username = TextEditingController();
  final _port = TextEditingController(text: '22');
  final _password = TextEditingController();
  final _gateway = TextEditingController();

  @override
  void dispose() {
    for (final node in _focus.values) {
      node.dispose();
    }
    _host.dispose();
    _username.dispose();
    _port.dispose();
    _password.dispose();
    _gateway.dispose();
    super.dispose();
  }

  void _connect() {
    if (!_formKey.currentState!.validate()) {
      final invalid = _fields.entries.firstWhere(
        (entry) => entry.value.currentState!.hasError,
      );
      _focus[invalid.key]!.requestFocus();
      WidgetsBinding.instance.addPostFrameCallback((_) {
        final target = invalid.value.currentContext;
        if (target != null && target.mounted) {
          Scrollable.ensureVisible(target, alignment: .4);
        }
      });
      return;
    }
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
      scrollable: true,
      insetPadding: const EdgeInsets.all(12),
      title: const Text('Connect over SSH'),
      content: SizedBox(
        width: 440,
        child: Form(
          key: _formKey,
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
              _field(_username, 'Username'),
              const SizedBox(height: 10),
              _field(
                _port,
                'Port',
                keyboardType: TextInputType.number,
                validator: _validatePort,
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
      key: _fields.putIfAbsent(
        controller,
        () => GlobalKey<FormFieldState<String>>(),
      ),
      focusNode: _focus.putIfAbsent(controller, () => FocusNode()),
      controller: controller,
      autofocus: controller == _host,
      autocorrect: false,
      enableSuggestions: false,
      textInputAction: (controller == (kIsWeb ? _gateway : _password))
          ? TextInputAction.done
          : TextInputAction.next,
      decoration: InputDecoration(
        labelText: label,
        hintText: hint,
        errorMaxLines: 6,
      ),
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

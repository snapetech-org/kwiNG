import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'package:dartssh2/dartssh2.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:web_socket_channel/web_socket_channel.dart';

import 'terminal_backend.dart';

typedef VerifyUnknownHost = Future<bool> Function({
  required String host,
  required int port,
  required String keyType,
  required String fingerprint,
});

class SshConnectionDetails {
  const SshConnectionDetails({
    required this.host,
    required this.port,
    required this.username,
    required this.password,
    this.webSocketGateway,
  });

  final String host;
  final int port;
  final String username;
  final String password;
  final String? webSocketGateway;
}

class SshTerminalBackend implements TerminalBackend {
  SshTerminalBackend({
    required SshConnectionDetails details,
    required this.verifyUnknownHost,
  }) : host = details.host,
       port = details.port,
       username = details.username,
       webSocketGateway = details.webSocketGateway,
       _password = details.password;

  final String host;
  final int port;
  final String username;
  final String? webSocketGateway;
  String _password;
  final VerifyUnknownHost verifyUnknownHost;

  @override
  String get label => 'SSH $username@$host';

  @override
  Future<TerminalSession> open({
    required int columns,
    required int rows,
  }) async {
    final gateway = webSocketGateway?.trim();
    final SSHSocket socket;
    if (gateway == null || gateway.isEmpty) {
      socket = await SSHSocket.connect(
        host,
        port,
        timeout: const Duration(seconds: 15),
      );
    } else {
      final uri = Uri.tryParse(gateway);
      if (uri == null ||
          !uri.hasAuthority ||
          (uri.scheme != 'wss' &&
              !(uri.scheme == 'ws' &&
                  (uri.host == 'localhost' || uri.host == '127.0.0.1')))) {
        throw const FormatException(
          'Use a wss:// SSH gateway URL. Plain ws:// is allowed only for localhost.',
        );
      }
      socket = await _WebSocketSshSocket.connect(uri);
    }
    const knownHostsPreferenceKey = 'kwing.ssh.known_hosts.v1';
    final preferences = SharedPreferencesAsync();
    var knownHostsText =
        await preferences.getString(knownHostsPreferenceKey) ?? '';
    var verificationError = 'The SSH host key was not trusted.';
    var password = _password;
    _password = '';
    final client = SSHClient(
      socket,
      username: username,
      onPasswordRequest: () => password,
      preferredAuthMethods: const [SSHAuthMethod.password],
      maxPasswordAttempts: 1,
      handshakeTimeout: const Duration(seconds: 20),
      authTimeout: const Duration(seconds: 45),
      onVerifyHostKeyBlob: (keyType, fingerprintBytes, hostKey) async {
        final knownHosts = SSHKnownHosts.parse(knownHostsText);
        switch (knownHosts.verify(host, hostKey, port: port)) {
          case SSHKnownHostStatus.known:
            return true;
          case SSHKnownHostStatus.changed:
            verificationError = 'The SSH host key changed. Verify the server through a trusted channel before reconnecting.';
            return false;
          case SSHKnownHostStatus.revoked:
            verificationError = 'The SSH host key is marked revoked.';
            return false;
          case SSHKnownHostStatus.unknown:
            final fingerprint = utf8.decode(fingerprintBytes);
            final accepted = await verifyUnknownHost(
              host: host,
              port: port,
              keyType: keyType,
              fingerprint: fingerprint,
            );
            if (!accepted) return false;
            final line = SSHKnownHosts.line(
              host,
              hostKey,
              port: port,
              hash: true,
            );
            knownHostsText = knownHostsText.isEmpty
                ? '$line\n'
                : '$knownHostsText\n$line\n';
            await preferences.setString(
              knownHostsPreferenceKey,
              knownHostsText,
            );
            return true;
        }
      },
    );

    try {
      await client.authenticated;
      password = '';
      final shell = await client.shell(
        pty: SSHPtyConfig(width: columns, height: rows),
      );
      return _SshTerminalSession(client, shell);
    } catch (_) {
      password = '';
      await client.close();
      if (verificationError != 'The SSH host key was not trusted.') {
        throw StateError(verificationError);
      }
      rethrow;
    }
  }
}

class _SshTerminalSession implements TerminalSession {
  _SshTerminalSession(this._client, this._shell);

  final SSHClient _client;
  final SSHSession _shell;
  bool _closed = false;

  @override
  Stream<Uint8List> get output => _shell.stdout;

  @override
  Future<void> write(Uint8List bytes) async {
    if (_closed) return;
    _shell.write(bytes);
    await _shell.flush();
  }

  @override
  void resize(int columns, int rows) {
    if (!_closed) _shell.resizeTerminal(columns, rows);
  }

  @override
  Future<void> close() async {
    if (_closed) return;
    _closed = true;
    _shell.close();
    await _client.close();
  }
}

class _WebSocketSshSocket implements SSHSocket {
  _WebSocketSshSocket(this._channel);

  final WebSocketChannel _channel;
  late final Stream<Uint8List> _stream = _channel.stream.map((event) {
    if (event is Uint8List) return event;
    if (event is List<int>) return Uint8List.fromList(event);
    if (event is ByteBuffer) return event.asUint8List();
    throw FormatException('SSH gateway sent a non-binary WebSocket message.');
  });
  late final StreamSink<List<int>> _sink = _BinaryWebSocketSink(_channel);

  static Future<_WebSocketSshSocket> connect(Uri uri) async {
    final channel = WebSocketChannel.connect(uri);
    await channel.ready.timeout(const Duration(seconds: 15));
    return _WebSocketSshSocket(channel);
  }

  @override
  Stream<Uint8List> get stream => _stream;

  @override
  StreamSink<List<int>> get sink => _sink;

  @override
  Future<void> get done => _channel.sink.done;

  @override
  Future<void> close() => _channel.sink.close();

  @override
  void destroy() {
    unawaited(_channel.sink.close());
  }

  @override
  Future<void> flush() async {}
}

class _BinaryWebSocketSink implements StreamSink<List<int>> {
  const _BinaryWebSocketSink(this._channel);

  final WebSocketChannel _channel;

  @override
  void add(List<int> data) {
    _channel.sink.add(Uint8List.fromList(data));
  }

  @override
  void addError(Object error, [StackTrace? stackTrace]) {
    _channel.sink.addError(error, stackTrace);
  }

  @override
  Future<void> addStream(Stream<List<int>> stream) async {
    await for (final data in stream) {
      add(data);
    }
  }

  @override
  Future<void> get done => _channel.sink.done;

  @override
  Future<void> close() => _channel.sink.close();
}

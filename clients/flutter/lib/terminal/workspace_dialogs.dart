// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

Future<bool> confirmTerminalAction(
  BuildContext context, {
  required String title,
  required String explanation,
  required String accept,
  String? details,
}) async {
  return await showDialog<bool>(
        context: context,
        builder: (context) => AlertDialog(
          scrollable: true,
          title: Text(title),
          content: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(explanation),
              if (details != null) ...[
                const SizedBox(height: 12),
                SelectableText(details, textDirection: TextDirection.ltr),
              ],
            ],
          ),
          actions: [
            TextButton(
              autofocus: true,
              onPressed: () => Navigator.pop(context, false),
              child: const Text('Cancel'),
            ),
            FilledButton(
              onPressed: () => Navigator.pop(context, true),
              child: Text(accept),
            ),
          ],
        ),
      ) ??
      false;
}

class WorkspaceHelp extends StatelessWidget {
  const WorkspaceHelp({super.key, required this.localAvailable});

  final bool localAvailable;

  @override
  Widget build(BuildContext context) {
    final apple = switch (defaultTargetPlatform) {
      TargetPlatform.iOS || TargetPlatform.macOS => true,
      _ => false,
    };
    final copy = apple ? 'Command+C' : 'Ctrl+Shift+C';
    final paste = apple ? 'Command+V' : 'Ctrl+Shift+V';
    final topics = <String, String>{
      'Connect': [
        if (localAvailable) 'The local shell runs on this device.',
        'Choose Connect to SSH host and enter your server, username, port and password.',
        if (kIsWeb) 'Your browser also needs a trusted secure WebSocket gateway that forwards binary messages to the server.',
        'Check new fingerprints with the host administrator before trusting a key. If a key changes, stop and verify it independently.',
      ].join(' '),
      'Move between controls': 'Press Ctrl+Shift+F6 or the remote select button in the terminal to open Terminal actions. Use Tab or the arrow keys to move, then Enter or select to activate. Escape goes back. Ctrl+Shift+F1 opens this guide. Plain Tab and F1 go to the terminal.',
      'Read and type': 'Review output opens a searchable, selectable snapshot. Refresh it to see new output. Input line uses a standard text field with an explicit Send button. Hide sensitive input before typing. The remote program may still echo what you send.',
      'Copy and paste':
          'Select text and press $copy or use Copy selection. Use $paste or Paste from clipboard to send text. Review multi-line pastes carefully. A newline can run a command immediately.',
      'Interrupt or reconnect': 'Interrupt sends Ctrl+C to the foreground program. It may stop work. If a session exits, review or copy its output before replacing it. Reconnecting over SSH needs a new password.',
      'Terminal bell': 'The bell count stays visible until you acknowledge it. This does not send a key to the session.',
    };
    return AlertDialog(
      scrollable: true,
      title: const Text('Terminal help'),
      content: SizedBox(
        width: 500,
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            for (final topic in topics.entries) ...[
              Semantics(
                header: true,
                child: Text(
                  topic.key,
                  style: Theme.of(context).textTheme.titleMedium,
                ),
              ),
              Text(topic.value),
              const SizedBox(height: 14),
            ],
          ],
        ),
      ),
      actions: [
        TextButton(
          autofocus: true,
          onPressed: () => Navigator.pop(context),
          child: const Text('Close'),
        ),
      ],
    );
  }
}

/// Output only enters the accessibility tree on request. Keep a stable
/// snapshot while new lines arrive so reading and selection do not jump.
class OutputReview extends StatefulWidget {
  const OutputReview({super.key, required this.snapshot, required this.source});
  final String Function() snapshot;
  final String source;

  @override
  State<OutputReview> createState() => _OutputReviewState();
}

class _OutputReviewState extends State<OutputReview> {
  static const _pageSize = 40;
  final _search = TextEditingController();
  late List<String> _lines;
  late List<String> _results;
  int _page = 0;
  int _revision = 0;

  @override
  void initState() {
    super.initState();
    _refresh();
  }

  void _refresh() {
    final text = widget.snapshot().trimRight();
    _lines = text.isEmpty ? [] : text.split('\n');
    _revision++;
    _filter();
  }

  void _filter() {
    final query = _search.text.toLowerCase();
    _results = query.isEmpty
        ? _lines
        : _lines.where((line) => line.toLowerCase().contains(query)).toList();
    _page = query.isEmpty && _results.isNotEmpty
        ? (_results.length - 1) ~/ _pageSize
        : 0;
  }

  @override
  void dispose() {
    _search.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final start = _page * _pageSize;
    final page = _results.skip(start).take(_pageSize).toList();
    return Scaffold(
      appBar: AppBar(
        leading: CloseButton(onPressed: () => Navigator.pop(context)),
        title: const Text('Review output'),
        actions: [
          IconButton(
            tooltip: 'Refresh output',
            onPressed: () => setState(_refresh),
            icon: const Icon(Icons.refresh),
          ),
        ],
      ),
      body: SafeArea(
        child: ListView(
          padding: const EdgeInsets.all(16),
          children: [
            Text(widget.source),
            const SizedBox(height: 12),
            TextField(
              controller: _search,
              enableSuggestions: false,
              autocorrect: false,
              decoration: const InputDecoration(
                labelText: 'Find lines in snapshot',
                border: OutlineInputBorder(),
              ),
              onChanged: (_) => setState(_filter),
            ),
            Wrap(
              crossAxisAlignment: WrapCrossAlignment.center,
              children: [
                IconButton(
                  tooltip: 'Previous lines',
                  onPressed: _page == 0 ? null : () => setState(() => _page--),
                  icon: const Icon(Icons.arrow_back),
                ),
                IconButton(
                  tooltip: 'Next lines',
                  onPressed: start + page.length >= _results.length
                      ? null
                      : () => setState(() => _page++),
                  icon: const Icon(Icons.arrow_forward),
                ),
                Semantics(
                  liveRegion: true,
                  child: Text(
                    page.isEmpty
                        ? (_search.text.isEmpty
                              ? 'No output yet'
                              : 'No matching lines')
                        : 'Lines ${start + 1}–${start + page.length} of ${_results.length}',
                  ),
                ),
              ],
            ),
            if (page.isNotEmpty)
              SelectableText(
                page.join('\n'),
                key: ValueKey((_revision, _page, _search.text)),
                style: const TextStyle(fontFamily: 'monospace'),
              ),
          ],
        ),
      ),
    );
  }
}

class InputLine extends StatefulWidget {
  const InputLine({super.key, required this.source});
  final String source;

  @override
  State<InputLine> createState() => _InputLineState();
}

class _InputLineState extends State<InputLine> {
  final _field = TextEditingController();
  bool _hidden = true;

  @override
  void dispose() {
    _field.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return AlertDialog(
      scrollable: true,
      title: const Text('Input line'),
      content: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            'Send one line and Enter to ${widget.source}. The program may echo it.',
          ),
          const SizedBox(height: 12),
          TextField(
            controller: _field,
            autofocus: true,
            enableSuggestions: false,
            autocorrect: false,
            obscureText: _hidden,
            inputFormatters: [
              FilteringTextInputFormatter.deny(RegExp(r'[\x00-\x1f\x7f-\x9f]')),
            ],
            decoration: const InputDecoration(labelText: 'Text to send'),
          ),
          CheckboxListTile(
            contentPadding: EdgeInsets.zero,
            value: _hidden,
            title: const Text('Hide input'),
            onChanged: (value) => setState(() => _hidden = value!),
          ),
        ],
      ),
      actions: [
        TextButton(
          onPressed: () => Navigator.pop(context),
          child: const Text('Cancel'),
        ),
        FilledButton(
          onPressed: () => Navigator.pop(context, _field.text),
          child: const Text('Send'),
        ),
      ],
    );
  }
}

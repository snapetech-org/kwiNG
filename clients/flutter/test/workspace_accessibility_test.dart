// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:kwing/terminal/terminal_backend.dart';
import 'package:kwing/terminal/terminal_workspace.dart';
import 'package:xterm_plus/xterm_plus.dart';

class FakeShell implements TerminalSession {
  final channel = StreamController<Uint8List>();
  final sent = <String>[];
  bool closed = false;
  bool failWrite = false;

  @override
  Stream<Uint8List> get output => channel.stream;

  void emit(String data) => channel.add(utf8.encode(data));

  @override
  void resize(int columns, int rows) {}

  @override
  Future<void> write(Uint8List bytes) async {
    if (failWrite) throw StateError('input error');
    sent.add(utf8.decode(bytes));
  }

  @override
  Future<void> close() async {
    closed = true;
    await channel.close();
  }
}

class FakeBackend implements TerminalBackend {
  final shells = <FakeShell>[];
  bool fail = false;
  @override
  String get label => 'Test shell';

  @override
  Future<TerminalSession> open({
    required int columns,
    required int rows,
  }) async {
    if (fail) throw StateError('Connection failed');
    final shell = FakeShell();
    shells.add(shell);
    return shell;
  }
}

Future<FakeBackend> load(
  WidgetTester tester, {
  double scale = 1,
  bool remote = false,
}) async {
  final backend = FakeBackend();
  await tester.pumpWidget(
    MaterialApp(
      theme: ThemeData.dark(useMaterial3: true),
      builder: (context, child) => MediaQuery(
        data: MediaQuery.of(context)
            .copyWith(textScaler: TextScaler.linear(scale)),
        child: child!,
      ),
      home: TerminalWorkspace(localBackend: remote ? null : backend),
    ),
  );
  await tester.pumpAndSettle();
  return backend;
}

Future<void> tap(WidgetTester tester, Finder target) async {
  await tester.ensureVisible(target);
  await tester.pumpAndSettle();
  await tester.tap(target);
  await tester.pumpAndSettle();
}

Future<void> shortcut(WidgetTester tester, LogicalKeyboardKey key) async {
  await tester.sendKeyDownEvent(LogicalKeyboardKey.controlLeft);
  await tester.sendKeyDownEvent(LogicalKeyboardKey.shiftLeft);
  await tester.sendKeyEvent(key);
  await tester.sendKeyUpEvent(LogicalKeyboardKey.shiftLeft);
  await tester.sendKeyUpEvent(LogicalKeyboardKey.controlLeft);
  await tester.pumpAndSettle();
}

void main() {
  testWidgets(
    'connection and bell status persist without broadcasting output',
    (tester) async {
      final backend = await load(tester);
      final session = backend.shells.single;
      expect(find.text('Connected · Test shell'), findsOneWidget);
      session.emit('do not broadcast\x07\x07');
      await tester.pumpAndSettle();
      expect(find.bySemanticsLabel(RegExp('do not broadcast')), findsNothing);
      await tap(tester, find.byTooltip('Acknowledge terminal bells (2)'));
      expect(find.byTooltip('Acknowledge terminal bells (2)'), findsNothing);
      expect(session.sent, isEmpty);
      await expectLater(tester, meetsGuideline(labeledTapTargetGuideline));
      await expectLater(tester, meetsGuideline(androidTapTargetGuideline));
    },
  );

  testWidgets('review stays still during output and refreshes on request', (
    tester,
  ) async {
    final session = (await load(tester)).shells.single;
    session.emit('alpha\r\nbravo');
    await tester.pump();
    await tap(tester, find.byTooltip('Review output'));
    expect(find.textContaining('alpha'), findsOneWidget);
    session.emit('\r\ncharlie');
    await tester.pumpAndSettle();
    expect(find.textContaining('charlie'), findsNothing);
    await tester.enterText(find.byType(TextField), 'CHARLIE');
    await tester.pumpAndSettle();
    expect(find.text('No matching lines'), findsOneWidget);
    await tap(tester, find.byTooltip('Refresh output'));
    expect(find.text('charlie'), findsOneWidget);
    expect(find.textContaining('alpha'), findsNothing);
    expect(session.sent, isEmpty);
  });

  testWidgets(
    'keyboard and TV escape routes leave ordinary keys for the shell',
    (tester) async {
      final session = (await load(tester)).shells.single;
      final view = tester.widget<TerminalView>(find.byType(TerminalView));
      view.focusNode!.requestFocus();
      await tester.pumpAndSettle();
      await shortcut(tester, LogicalKeyboardKey.f6);
      expect(find.text('Terminal actions'), findsOneWidget);
      await tester.sendKeyEvent(LogicalKeyboardKey.escape);
      await tester.pumpAndSettle();
      expect(view.focusNode!.hasFocus, isTrue);
      await shortcut(tester, LogicalKeyboardKey.f1);
      expect(find.text('Terminal help'), findsOneWidget);
      await tap(tester, find.text('Close'));
      await tester.sendKeyEvent(LogicalKeyboardKey.select);
      await tester.pumpAndSettle();
      expect(find.text('Terminal actions'), findsOneWidget);
      await tap(tester, find.text('Close'));
      expect(session.sent, isEmpty);
      await tester.sendKeyEvent(LogicalKeyboardKey.tab);
      await tester.pump();
      expect(session.sent, contains('\t'));
    },
  );

  testWidgets('input line is private, sends once and rejects a stale session', (
    tester,
  ) async {
    final session = (await load(tester)).shells.single;
    await tap(tester, find.byTooltip('Input line'));
    expect(
      tester.widget<TextField>(find.byType(TextField)).obscureText,
      isTrue,
    );
    await tester.enterText(find.byType(TextField), 'hello');
    await tap(tester, find.text('Send'));
    expect(session.sent, ['hello\r']);
    await tap(tester, find.byTooltip('Input line'));
    await tester.enterText(find.byType(TextField), 'stale');
    await session.channel.close();
    await tester.pump();
    await tap(tester, find.text('Send'));
    expect(session.sent, ['hello\r']);
    expect(find.textContaining('Nothing was sent'), findsOneWidget);
    expect(find.byTooltip('Interrupt (Ctrl+C)'), findsNothing);
    expect(find.text('Exited · Test shell'), findsOneWidget);
    expect(find.byTooltip('Review output'), findsOneWidget);
  });

  testWidgets('control paste needs confirmation and never sends on cancel', (
    tester,
  ) async {
    final session = (await load(tester)).shells.single;
    final view = tester.widget<TerminalView>(find.byType(TerminalView));
    view.onPasteText!('one\ntwo');
    await tester.pumpAndSettle();
    await tap(tester, find.text('Cancel'));
    expect(session.sent, isEmpty);
    view.onPasteText!('one\ntwo');
    await tester.pumpAndSettle();
    await tap(tester, find.text('Paste'));
    expect(session.sent.single, contains('two'));
  });

  testWidgets(
    'replacement keeps old session on cancel or failure and closes on success',
    (tester) async {
      final backend = await load(tester);
      final original = backend.shells.single;
      Future<void> restart() async {
        await tap(tester, find.byTooltip('Terminal actions'));
        await tap(tester, find.text('Restart local shell'));
      }

      await restart();
      await tester.sendKeyEvent(LogicalKeyboardKey.enter);
      await tester.pumpAndSettle();
      expect(backend.shells.length, 1);
      expect(original.closed, isFalse);
      backend.fail = true;
      await restart();
      await tap(tester, find.text('Replace terminal'));
      expect(original.closed, isFalse);
      expect(find.textContaining('Connection failed'), findsOneWidget);
      await tap(tester, find.byTooltip('Interrupt (Ctrl+C)'));
      expect(original.sent, ['\x03']);
      backend.fail = false;
      await restart();
      await tap(tester, find.text('Replace terminal'));
      expect(original.closed, isTrue);
      expect(backend.shells.length, 2);
    },
  );

  testWidgets(
    'write errors stay visible while connected and can be dismissed',
    (tester) async {
      final session = (await load(tester)).shells.single;
      session.failWrite = true;
      await tap(tester, find.byTooltip('Interrupt (Ctrl+C)'));
      expect(find.textContaining('Input failed'), findsOneWidget);
      await tap(tester, find.byTooltip('Dismiss message'));
      expect(find.textContaining('Input failed'), findsNothing);
    },
  );

  testWidgets(
    'remote-only client guides login and focuses the first invalid field',
    (tester) async {
      debugDefaultTargetPlatformOverride = TargetPlatform.iOS;
      try {
        await load(tester, remote: true);
        expect(find.text('Start local shell'), findsNothing);
        await tap(tester, find.text('Connect over SSH'));
        await tap(tester, find.text('Connect'));
        expect(find.text('Enter a host name.'), findsOneWidget);
        final host = tester.widget<TextField>(find.byType(TextField).first);
        expect(host.focusNode!.hasFocus, isTrue);
      } finally {
        debugDefaultTargetPlatformOverride = null;
      }
    },
  );

  testWidgets(
    'review pages across retained output and handles end of session',
    (tester) async {
      final session = (await load(tester)).shells.single;
      session.emit(List.generate(85, (i) => 'record-$i').join('\r\n'));
      await tester.pumpAndSettle();
      await session.channel.close();
      await tester.pumpAndSettle();
      await tap(tester, find.byTooltip('Review output'));
      expect(find.textContaining('record-84'), findsOneWidget);
      await tap(tester, find.byTooltip('Previous lines'));
      expect(find.textContaining('record-45'), findsOneWidget);
      await tap(tester, find.byTooltip('Previous lines'));
      expect(find.textContaining('record-0'), findsOneWidget);
      await tap(tester, find.byTooltip('Next lines'));
      expect(find.textContaining('record-45'), findsOneWidget);
    },
  );

  testWidgets(
    'zoom, selection feedback and special keys are available without a keyboard',
    (tester) async {
      final session = (await load(tester)).shells.single;
      Future<void> action(String name) async {
        await tap(tester, find.byTooltip('Terminal actions'));
        await tap(tester, find.text(name));
      }

      double size() => tester
          .widget<TerminalView>(find.byType(TerminalView))
          .textStyle
          .fontSize;
      final original = size();
      await action('Larger terminal text');
      expect(size(), greaterThan(original));
      await action('Reset terminal text size');
      expect(size(), original);
      await action('Copy selection');
      expect(find.textContaining('Select text first'), findsOneWidget);
      expect(session.sent, isEmpty);
      await action('Send Escape');
      await action('Send Tab');
      await action('Send Enter');
      expect(session.sent, ['\x1b', '\t', '\r']);
    },
  );

  testWidgets(
    'a switched or exited session cannot receive an outstanding paste',
    (tester) async {
      final session = (await load(tester)).shells.single;
      tester.widget<TerminalView>(find.byType(TerminalView)).onPasteText!(
        'one\ntwo',
      );
      await tester.pumpAndSettle();
      await session.channel.close();
      await tester.pumpAndSettle();
      await tap(tester, find.text('Paste'));
      expect(session.sent, isEmpty);
    },
  );

  for (final platform in TargetPlatform.values) {
    testWidgets('large text and compact viewport on ${platform.name}', (
      tester,
    ) async {
      tester.view.devicePixelRatio = 1;
      tester.view.physicalSize = const Size(320, 480);
      addTearDown(tester.view.resetPhysicalSize);
      addTearDown(tester.view.resetDevicePixelRatio);
      debugDefaultTargetPlatformOverride = platform;
      try {
        final session = (await load(tester, scale: 2)).shells.single;
        session.emit('\x07');
        await tester.pumpAndSettle();
        await tap(tester, find.byTooltip('Terminal help'));
        await tap(tester, find.text('Close'));
        await tap(tester, find.byTooltip('Terminal actions'));
        await tap(tester, find.text('Connect to SSH host'));
        await tap(tester, find.text('Connect'));
        expect(find.text('Enter a host name.'), findsOneWidget);
      } finally {
        debugDefaultTargetPlatformOverride = null;
      }
    });
  }
}

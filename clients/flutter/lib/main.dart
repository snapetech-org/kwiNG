import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/semantics.dart';
import 'package:kwing/terminal/terminal_workspace.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  // Publish web controls for the lifetime of the app, including the first
  // remote connection prompt. Native platforms follow their accessibility service.
  if (kIsWeb) SemanticsBinding.instance.ensureSemantics();
  runApp(const KwingApp());
}

class KwingApp extends StatelessWidget {
  const KwingApp({super.key});

  ThemeData _theme({bool highContrast = false}) {
    final scheme = ColorScheme.fromSeed(
      seedColor: const Color(0xff86a7ff),
      brightness: Brightness.dark,
      surface: highContrast ? Colors.black : const Color(0xff191c23),
      contrastLevel: highContrast ? 1 : 0,
    );
    return ThemeData(
      colorScheme: scheme,
      scaffoldBackgroundColor: highContrast
          ? Colors.black
          : const Color(0xff111318),
      materialTapTargetSize: MaterialTapTargetSize.padded,
      visualDensity: VisualDensity.standard,
      focusColor: scheme.primary.withValues(alpha: highContrast ? .48 : .28),
      useMaterial3: true,
    );
  }

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'KwiNG',
      debugShowCheckedModeBanner: false,
      theme: _theme(),
      highContrastTheme: _theme(highContrast: true),
      home: const TerminalWorkspace(),
    );
  }
}

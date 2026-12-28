import 'package:flutter/material.dart';
import 'package:kwing/terminal/terminal_workspace.dart';

void main() {
  runApp(const KwingApp());
}

class KwingApp extends StatelessWidget {
  const KwingApp({super.key});

  @override
  Widget build(BuildContext context) {
    const background = Color(0xff111318);
    return MaterialApp(
      title: 'KwiNG',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        brightness: Brightness.dark,
        colorScheme: ColorScheme.fromSeed(
          seedColor: const Color(0xff86a7ff),
          brightness: Brightness.dark,
          surface: const Color(0xff191c23),
        ),
        scaffoldBackgroundColor: background,
        useMaterial3: true,
      ),
      home: const TerminalWorkspace(),
    );
  }
}

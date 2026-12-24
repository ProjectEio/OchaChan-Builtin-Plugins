// Test-only Flutter entry point for the separate System 4 smoke-test APK.
import 'dart:io';

import 'package:material_ui/material_ui.dart';
import 'package:ocha_engine/core/engine.dart';
import 'package:ocha_engine/widgets/game_canvas.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  runApp(const MaterialApp(home: _TestHome()));
}

class _TestHome extends StatefulWidget {
  const _TestHome();

  @override
  State<_TestHome> createState() => _TestState();
}

class _TestState extends State<_TestHome> {
  String label = '正在启动 System 4…';
  bool busy = false;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => launch());
  }

  Future<void> launch() async {
    if (busy || !mounted) return;
    setState(() => busy = true);
    try {
      await _run();
      label = '已退出游戏，存档保留在此测试容器中';
    } catch (error) {
      label = error.toString();
    } finally {
      if (mounted) setState(() => busy = false);
    }
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    body: Center(
      child: Column(
        mainAxisSize: MainAxisSize.min,
        children: [
          Text(busy ? '正在启动 System 4…' : label),
          if (!busy) FilledButton(onPressed: launch, child: const Text('重新启动')),
        ],
      ),
    ),
  );
}

Future<void> _run() async {
  final engine = await Engine.open(developerMode: true);
  final store = engine.storage;
  final logFile = File('${store.base}/checks');
  void log(String value) {
    debugPrint(value);
    logFile.writeAsStringSync('$value\n', mode: FileMode.append, flush: true);
  }

  try {
    final plugin = '${store.base}/system4.zip';
    if ((await store.catalog()).isEmpty) store.install(plugin);
    final idFile = File('${store.base}/game.id');
    if (!idFile.existsSync()) {
      final info = await engine.inspect('${store.base}/game.zip');
      if (info.engine?.id != 'system4') throw StateError('ZIP preview $info');
      log('PREVIEW ${info.fileCount}');
      final summary = await engine.importGame(info);
      log('IMPORT $summary');
      if (summary['playable'] != 'yes') throw StateError('Not launchable');
      idFile.writeAsStringSync(summary['id']!);
    }
    final id = idFile.readAsStringSync();
    final canvas = await GameCanvas.open(engine, id, ['system4'], log);
    try {
      log('OPEN ${canvas.playerEntry}');
      await canvas.runPlayer(id, () => log('FRAME'));
      log('RETURN');
    } finally {
      canvas.dispose();
    }
  } catch (error, stack) {
    log('ERROR $error\n$stack');
    rethrow;
  }
}

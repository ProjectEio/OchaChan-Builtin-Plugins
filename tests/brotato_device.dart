// Disposable, debuggable Android application only. Inputs live in files/.
import 'dart:io';

import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';
import 'package:ocha_engine/core/engine.dart';
import 'package:ocha_engine/core/native.dart';
import 'package:ocha_engine/input/runtime_input.dart';
import 'package:ocha_engine/widgets/game_canvas.dart';

Set<String> runtimeFiles() {
  final lines = File('/proc/self/maps').readAsLinesSync();
  return {
    for (final path in ['libgodo3_android.so', 'libbrotato_deps.so'])
      if (lines.any((line) => line.contains('/$path'))) path,
  };
}

void showGame(GameCanvas view) {
  final router = InputRouter({}, view.input);
  runApp(
    MaterialApp(
      home: Center(
        child: AspectRatio(
          aspectRatio: 16 / 9,
          child: LayoutBuilder(
            builder: (_, bounds) {
              void send(PointerEvent e) => router.pointer(e, bounds.biggest);
              return Listener(
                onPointerDown: send,
                onPointerMove: send,
                onPointerUp: send,
                onPointerCancel: send,
                child: Texture(textureId: view.textureId!),
              );
            },
          ),
        ),
      ),
    ),
  );
}

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  await SystemChrome.setPreferredOrientations([
    DeviceOrientation.landscapeLeft,
  ]);
  await SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
  final engine = await Engine.open(developerMode: true);
  final store = engine.storage;
  final results = File('${store.base}/brotato-results');
  void log(String line) =>
      results.writeAsStringSync('$line\n', mode: FileMode.append, flush: true);
  runApp(const MaterialApp(home: Center(child: Text('Brotato 导入测试'))));
  try {
    const engines = ['brotato'];
    for (final plugin in engines) {
      if (Directory('${store.plugins}/$plugin').existsSync()) {
        store.remove(plugin);
      }
      store.install('${store.base}/$plugin.zip');
    }
    if (runtimeFiles().isNotEmpty) throw StateError('Eager load on install');
    final info = await engine.inspect(
      '${store.base}/Brotato.pck',
      engines: engines,
    );
    final previous = File('${store.base}/brotato-id');
    if (!previous.existsSync()) {
      final game = await engine.importGame(info);
      if (game['engine_id'] != 'brotato' || game['playable'] != 'yes') {
        throw StateError('Import $game');
      }
      previous.writeAsStringSync(game['id']!);
      log('IMPORT ${game['id']} ${game['entry']}');
    }
    final id = previous.readAsStringSync();
    if (runtimeFiles().isNotEmpty) throw StateError('Eager load on import');
    GameCanvas? disabled;
    try {
      disabled = await GameCanvas.open(engine, id, const [], log);
    } catch (error) {
      log('DISABLED $error');
    }
    if (disabled != null || runtimeFiles().isNotEmpty) {
      disabled?.dispose();
      throw StateError('Disabled plugin started');
    }
    log('PASS no runtime on install, import or disabled launch');
    final (headless, _) = await engine.start(id, engines);
    try {
      if (runtimeFiles().isNotEmpty) throw StateError('Loaded without surface');
      log('PASS no runtime before first surface');
    } finally {
      await headless.send(const SessionEvent(NativeEvent.stop));
    }
    for (int i = 0; i < 2; i++) {
      final view = await GameCanvas.open(engine, id, engines, log);
      try {
        if (view.playerEntry != null || view.textureId == null) {
          throw StateError('Expected native game texture');
        }
        showGame(view);
        await Future<void>.delayed(const Duration(seconds: 8));
        if (runtimeFiles().length != 2) throw StateError('Missing libraries');
        log('OPEN $i texture=${view.textureId}');
        if (i == 0) {
          view.setPaused(true);
          await Future<void>.delayed(const Duration(milliseconds: 500));
          view.setPaused(false);
          await Future<void>.delayed(const Duration(milliseconds: 500));
        } else {
          final stop = File('${store.base}/brotato-stop');
          for (int j = 0; j < 300 && !stop.existsSync(); j++) {
            await Future<void>.delayed(const Duration(seconds: 1));
          }
        }
      } finally {
        runApp(const MaterialApp(home: Center(child: Text('停止测试'))));
        view.dispose();
      }
      for (int j = 0; j < 100 && runtimeFiles().isNotEmpty; j++) {
        await Future<void>.delayed(const Duration(milliseconds: 100));
      }
      if (runtimeFiles().isNotEmpty) throw StateError('Runtime still mapped');
      log('UNLOAD $i');
    }
  } catch (error, stack) {
    log('ERROR $error\n$stack');
    rethrow;
  }
}

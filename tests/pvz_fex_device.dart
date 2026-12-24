// Run only in a disposable test app, with the plugin and fixture under files/.
import 'dart:io';

import 'package:material_ui/material_ui.dart';
import 'package:ocha_engine/core/engine.dart';
import 'package:ocha_engine/core/native.dart';
import 'package:ocha_engine/input/runtime_input.dart';
import 'package:ocha_engine/widgets/game_canvas.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  final engine = await Engine.open(developerMode: true);
  final store = engine.storage;
  final results = File('${store.base}/fex-results');
  void log(String message) => results.writeAsStringSync(
    '$message\n',
    mode: FileMode.append,
    flush: true,
  );
  runApp(const MaterialApp(home: Center(child: Text('FEX 直通测试'))));
  try {
    store.install('${store.base}/pvz.zip');
    final real = File('${store.base}/game.zip').existsSync();
    final info = await engine.inspect(
      '${store.base}/${real ? 'game' : 'fex-test'}.zip',
    );
    if (info.engine?.id != 'pvz') {
      throw StateError('Preview $info');
    }
    final game = await engine.importGame(info);
    final id = game['id']!;
    log('IMPORT $id ${game['runtime']} ${game['entry']}');
    final guest = File('${store.base}/library/$id/guest.txt');
    final view = await GameCanvas.open(engine, id, ['pvz'], log);
    try {
      if (view.playerEntry != null || view.textureId == null) {
        throw StateError('Expected a direct texture');
      }
      final router = InputRouter({}, view.input);
      runApp(
        MaterialApp(
          home: Center(
            child: AspectRatio(
              aspectRatio: 16 / 9,
              child: LayoutBuilder(
                builder: (_, bounds) {
                  void send(PointerEvent event) =>
                      router.pointer(event, bounds.biggest);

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
      if (real) {
        log('OPEN $id');
        const duration = int.fromEnvironment(
          'PVZ_TEST_SECONDS',
          defaultValue: 60,
        );
        await Future<void>.delayed(const Duration(seconds: duration));
        return;
      }
      for (int i = 0; i < 100; i++) {
        if (guest.existsSync() && guest.readAsStringSync().contains('DRAW\n')) {
          break;
        }
        await Future<void>.delayed(const Duration(milliseconds: 50));
      }
      await view.send(
        const SessionEvent(NativeEvent.down, device: 1, phase: 1, x: .5, y: .5),
      );
      await view.send(
        const SessionEvent(
          NativeEvent.touch,
          device: 1,
          phase: 2,
          x: .5,
          y: .5,
        ),
      );
      for (int i = 0; i < 100; i++) {
        if (guest.existsSync() && guest.readAsStringSync().contains('CENTER')) {
          log('PASS ${guest.readAsStringSync()}');
          return;
        }
        await Future<void>.delayed(const Duration(milliseconds: 50));
      }
      throw StateError('No click received');
    } finally {
      view.dispose();
    }
  } catch (e, stack) {
    log('ERROR $e\n$stack');
    rethrow;
  }
}

// Android integration test entry for a disposable OchaChan installation.
// Place pvzfusion.zip and fusion.zip in files/ before starting the activity.
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';

import 'package:crypto/crypto.dart';
import 'package:ffi/ffi.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:ocha_engine/core/engine.dart';
import 'package:ocha_engine/core/native.dart';
import 'package:path_provider/path_provider.dart';

typedef _Check = Int32 Function(
  Pointer<Uint8>,
  UintPtr,
  Pointer<Uint32>,
  UintPtr,
);
typedef _Call = int Function(Pointer<Uint8>, int, Pointer<Uint32>, int);

// Explicit test entry only. The library browser and the import path must
// never run a guest program. Hash the private copy we pass to FEX.
Future<void> checkFex(
  Engine engine,
  Map<String, String> game,
  void Function(String, Object) record,
  String library,
) async {
  final store = engine.storage;
  final entry = File("${store.game(game['id']!)}/data/${game['entry']}");
  final file = File('${entry.parent.path}/GameAssembly.dll');
  if (await file.length() != 62642176) throw StateError('Wrong DLL size');
  final bytes = await file.readAsBytes();
  final hash = sha256.convert(bytes).toString();
  if (hash !=
      'e28041c9de2a36f884bd28f7ea16cd8635f7e68dd7cfab8968c3893408871c21') {
    throw StateError('Wrong game build');
  }
  record('fex-input', hash);
  final plugin = DynamicLibrary.open(library);
  try {
    final run = plugin.lookupFunction<_Check, _Call>('pvzfusion_fex_check');
    const words = 8 + 128 * 8;
    using((arena) {
      final data = arena<Uint8>(bytes.length);
      data.asTypedList(bytes.length).setAll(0, bytes);
      final out = arena<Uint32>(words);
      final status = run(data, bytes.length, out, words);
      final result = out.asTypedList(words);
      record('fex-bridge', [status, ...result.take(8)]);
      if (status != 0) throw StateError('FEX error $status');
      record('fex-vectors', result.sublist(8));
    });
  } finally {
    plugin.close();
  }
}

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  if (!Platform.isAndroid) throw UnsupportedError('Android only');
  final base = await getApplicationSupportDirectory();
  final result = File('${base.path}/pvzfusion-results.jsonl');
  result.writeAsStringSync('');
  void record(String stage, Object value) {
    result.writeAsStringSync(
      '${jsonEncode({'stage': stage, 'value': value})}\n',
      mode: FileMode.append,
      flush: true,
    );
  }

  const engines = ['pvzfusion'];
  final test = await base.createTemp('pvzfusion-test-');
  try {
    // The private probe installs an unsigned ZIP in this temporary directory.
    final engine = Engine(test, developerMode: true);
    final id = engine.storage.install('${base.path}/pvzfusion.zip');
    record('installed', id);
    if (id != engines.single) throw StateError('Unexpected plugin $id');
    final info = await engine.inspect(
      '${base.path}/fusion.zip',
      engines: engines,
    );
    record('preview', [info.fileCount, info.totalBytes]);
    final game = await engine.importGame(info);
    record('imported', game);
    if (game['engine_id'] != id) throw StateError('Unexpected engine');
    var library = '${engine.storage.plugins}/pvzfusion/pvzfusion.so';
    if (const bool.fromEnvironment('PVZFUSION_TEST_UNITY')) {
      List<String> mapped() {
        final lines = File('/proc/self/maps').readAsLinesSync();
        return [
          for (final file in ['libmain.so', 'libunity.so', 'libil2cpp.so'])
            if (lines.any((line) => line.endsWith('/$file'))) file,
        ];
      }

      final before = mapped();
      record('unity-before', before);
      if (before.isNotEmpty) throw StateError('Unity loaded during import');
      const channel = MethodChannel('dev.ocha/pvzfusion-test');
      final state = await channel.invokeMapMethod<String, Object?>('load', {
        'test': test.path.split('/').last,
      });
      final after = mapped();
      record('unity-load', {...?state, 'mapped': after});
      if (state?['nativeLoader'] != true || after.length != 3) {
        throw StateError('Native player loading failed');
      }
      library = '${test.path}/native/libil2cpp.so';
    }
    if (const bool.fromEnvironment('PVZFUSION_TEST_FEX')) {
      await checkFex(engine, game, record, library);
    }

    // Check native admission even if the library UI already disallows play.
    final (session, _) = await engine.start(game['id']!, engines);
    try {
      if (game['playable'] != 'yes') {
        throw StateError('An index-only game started');
      }
      record('session-opened', session.id);
    } finally {
      await session.send(const SessionEvent(NativeEvent.stop));
    }
    // A successful headless session still needs a rendered level and input tests.
    record('session-closed', true);
  } catch (error, stack) {
    record('error', error.toString());
    debugPrint('$error\n$stack');
    rethrow;
  } finally {
    await test.delete(recursive: true);
  }
}

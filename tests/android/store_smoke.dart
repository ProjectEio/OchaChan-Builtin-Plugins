// Android-only smoke test. Run as an alternate Flutter entry point with a
// development-signed QA build. All writes go into an isolated temporary store.
import 'dart:convert';
import 'dart:io';

import 'package:archive/archive.dart';
import 'package:flutter/widgets.dart';
import 'package:ocha_engine/core/plugin_index.dart';
import 'package:ocha_engine/core/release_client.dart';
import 'package:ocha_engine/core/storage.dart';
import 'package:ocha_engine/core/updates.dart';

void check(bool ok, String message) {
  if (!ok) throw StateError(message);
}

Future<void> exercise(Directory directory) async {
  const client = ReleaseClient();
  final updates = Updates(directory.path);
  await updates.refresh();
  final channel = updates.channel;
  if (channel == null) throw StateError(updates.error!);
  final entries = await client.readIndex(Updates.index, channel);
  final ink = entries.singleWhere((item) => item.id == 'ink');
  final file = await client.download(
    ink.url,
    ink,
    File('${directory.path}/ink.ocha'),
    (_) {},
  );
  final (proof, payload) = await verifyPlugin(
    await file.readAsBytes(),
    channel,
    listing: ink,
  );
  final zip = ZipDecoder().decodeBytes(payload, verify: true);
  // Use the original signed payload unchanged. Only the test transport switches
  // from an OCHA wrapper to detached ZIP, without publishing any test release.
  final row = {
    'id': ink.id,
    'version': ink.version,
    'url': ink.url
        .replace(path: ink.url.path.replaceFirst('.ocha', '.zip'))
        .toString(),
    'size': proof.info['size'],
    'sha256': proof.info['sha256'],
    'ini': utf8.decode(zip.findFile('ocha.ini')!.content),
    'proof': jsonDecode(utf8.decode(proof.header)),
  };
  final bytes = utf8.encode(
    jsonEncode({
      'schema': 1,
      'plugins': [row],
    }),
  );
  final listing = StorePlugin.decodeIndex(bytes, channel).single;
  final storage = Storage(directory.path, channel: channel);
  final archive = File('${directory.path}/ink.zip')..writeAsBytesSync(payload);
  await storage.installFile(archive.path, download: listing);
  check((await storage.catalog()).length == 1, 'Detached installation failed');
  try {
    await storage.installFile(file.path, download: ink);
    throw StateError('Same-version reinstallation was accepted');
  } on FormatException catch (error) {
    check(error.message.contains('相同或更新的版本'), 'Expected the version check');
  }
  final offline = Storage(directory.path);
  check((await offline.catalog()).length == 1, 'Offline catalog failed');
  check(
    await offline.sessionPlugins(['ink']) == 'ink',
    'Offline launch failed',
  );
  final development = Storage(
    directory.path,
    developerMode: true,
    channel: channel,
  );
  archive.writeAsBytesSync([...payload, 0]);
  try {
    await development.installFile(archive.path, download: listing);
    throw StateError('Modified ZIP installed in developer mode');
  } on FormatException {
    check(
      (await storage.catalog()).length == 1,
      'Invalid update removed the previous plugin',
    );
  }
  final ini = File('${storage.plugins}/ink/ocha.ini');
  ini.writeAsStringSync('name=changed');
  check((await storage.catalog()).isEmpty, 'Modified files remained active');
  await storage.installFile(file.path, download: ink);
  check((await storage.catalog()).length == 1, 'Signed replacement failed');
  channel.revoked.add(proof.info['serial']);
  check(
    (await Storage(directory.path, revoked: channel.revoked).catalog()).isEmpty,
    'Offline revocation failed',
  );
  check(
    (await storage.catalog()).isEmpty,
    'Revoked certificate remained active',
  );
  check(
    StorePlugin.decodeIndex(bytes, channel).isEmpty,
    'Revoked package remained listed',
  );
}

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  void status(String text) => runApp(
    Directionality(
      textDirection: TextDirection.ltr,
      child: Center(child: Text(text)),
    ),
  );
  status('Running store checks');
  final tmp = await Directory.systemTemp.createTemp('ocha-store-smoke-');
  try {
    await exercise(tmp);
    status('Store checks passed');
    print(
      'OCHA_STORE_TEST PASS detached ZIP, offline launch, invalid update, replacement, revocation',
    );
  } catch (error, stack) {
    status('Store checks failed\n$error');
    print('OCHA_STORE_TEST FAIL $error\n$stack');
    rethrow;
  } finally {
    await tmp.delete(recursive: true);
  }
}

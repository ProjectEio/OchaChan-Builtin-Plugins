// Cross-check CI's manifest and all release files with the client's verifier.
import 'dart:io';

import 'package:archive/archive.dart';
import 'package:ocha_engine/core/plugin_index.dart';
import 'package:ocha_engine/core/trust.dart';

Future<void> main(List<String> args) async {
  if (args.length != 3) {
    throw ArgumentError(
      'Usage: check_store.dart channel.json manifest.json <directory>',
    );
  }
  final channel = await Channel.decode(await File(args[0]).readAsBytes());
  channel.validate(null);
  final plugins = StorePlugin.decodeIndex(
    await File(args[1]).readAsBytes(),
    channel,
  );
  if (plugins.isEmpty) throw StateError('No active plugins');
  for (final item in plugins) {
    final filename = item.url.pathSegments.last;
    final bytes = await File('${args[2]}/$filename').readAsBytes();
    final (proof, payload) = await verifyPlugin(bytes, channel, listing: item);
    final directory = Directory.systemTemp.createTempSync('ocha-audit-');
    try {
      for (final entry in ZipDecoder().decodeBytes(payload, verify: true)) {
        if (!entry.isFile) continue;
        if ((entry.name.contains(':') || entry.name.contains('\\')) ||
            entry.name
                .split('/')
                .any((p) => p.isEmpty || p == '.' || p == '..')) {
          throw FormatException('Unsafe entry ${entry.name}');
        }
        final file = File('${directory.path}/${entry.name}');
        file.parent.createSync(recursive: true);
        file.writeAsBytesSync(entry.content);
      }
      proof.verifyDirectory(directory);
      final binary = File('${directory.path}/${item.id}.so');
      binary.writeAsBytesSync([0]);
      var blocked = false;
      try {
        proof.verifyDirectory(directory);
      } on FormatException {
        blocked = true;
      }
      if (!blocked) throw StateError('Tampered library passed verification');
    } finally {
      directory.deleteSync(recursive: true);
    }
  }

  print('Verified ${plugins.length} signed packages and mutation checks');
}

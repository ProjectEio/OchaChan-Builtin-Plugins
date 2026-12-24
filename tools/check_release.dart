// Verify Python-signed release assets with the application's verifier.
import 'dart:io';

import 'package:ocha_engine/core/trust.dart';

Future<void> main(List<String> args) async {
  final root = args.single;
  final channel = await Channel.decode(
    await File('$root/channel.json').readAsBytes(),
  );
  channel.validate(null);
  channel.app.check(await File('$root/app/Ocha.apk').readAsBytes());
  print(
    'Verified signed channel and Ocha.apk v${channel.app.version}+${channel.build}',
  );
}

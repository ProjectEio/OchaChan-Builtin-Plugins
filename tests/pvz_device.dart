// The pvz package now uses the same FEX entry point for real EXEs and the fixture.
import 'pvz_fex_device.dart' as direct;

Future<void> main() => direct.main();

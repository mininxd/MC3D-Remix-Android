import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

SDK_DIR = pathlib.Path(__file__).resolve().parents[1]
TOOLS_DIR = SDK_DIR / "tools"
sys.path.insert(0, str(TOOLS_DIR))

from mcdk_cli import generate_mod_id
from validate_mod import validate_mod_dir


class ModIdTests(unittest.TestCase):
    def test_validator_rejects_rider_animation_out_of_range(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_id": "animated-bike",
                    "mod_name": "Animated Bike",
                    "description": "Test rider animation validation.",
                    "author": "Test",
                    "version": "1.0.0",
                }),
                encoding="utf-8",
            )
            (mod_dir / "models").mkdir()
            (mod_dir / "models" / "bike.obj").write_text(
                "o body\ng body\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"
                "o rider\ng rider\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 4 5 6\n",
                encoding="utf-8",
            )
            (mod_dir / "main.lua").write_text(
                "mc3.car.register_vehicle({id='bike', name='Bike', class='SportBike', "
                "obj='models/bike.obj', rider={groups='rider', "
                "animation={lean=0.76}}})\n",
                encoding="utf-8",
            )
            errors, _, _ = validate_mod_dir(mod_dir)
        self.assertTrue(any("rider animation lean" in error for error in errors))

    def test_generate_mod_id_normalizes_project_folder(self):
        self.assertEqual(generate_mod_id("Honda-CB Icikiwir"), "honda_cb_icikiwir")

    def test_generate_mod_id_truncates_to_supported_length(self):
        self.assertEqual(len(generate_mod_id("a" * 80)), 64)

    def test_generate_mod_id_falls_back_for_non_ascii_input(self):
        self.assertEqual(generate_mod_id("東京"), "mod")

    def test_validator_accepts_generated_identifier(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_id": "honda_cb_icikiwir",
                    "mod_name": "Honda CB",
                    "description": "Motorcycle mod",
                    "author": "Test",
                    "version": "1.0.0",
                }),
                encoding="utf-8",
            )
            errors, _, _ = validate_mod_dir(mod_dir)
        self.assertEqual(errors, [])

    def test_validator_rejects_invalid_identifier(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_id": "Honda CB",
                    "mod_name": "Honda CB",
                    "description": "Motorcycle mod",
                    "author": "Test",
                    "version": "1.0.0",
                }),
                encoding="utf-8",
            )
            errors, _, _ = validate_mod_dir(mod_dir)
        self.assertTrue(any("'mod_id'" in error for error in errors))

    def test_validator_keeps_legacy_manifest_compatible(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_name": "Legacy",
                    "description": "Older mod",
                    "author": "Test",
                    "version": "1.0.0",
                }),
                encoding="utf-8",
            )
            errors, warnings, _ = validate_mod_dir(mod_dir)
        self.assertEqual(errors, [])
        self.assertTrue(any("no 'mod_id'" in warning for warning in warnings))

    def test_init_generates_mod_id_from_project_folder(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            result = subprocess.run(
                [
                    str(SDK_DIR / "bin" / "mcdk"),
                    "init",
                    "--yes",
                    "--out",
                    temp_dir,
                    "--folder",
                    "Honda-CB Icikiwir",
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            metadata_path = pathlib.Path(temp_dir) / "Honda-CB Icikiwir" / "metadata.json"
            metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
        self.assertEqual(metadata["mod_id"], "honda_cb_icikiwir")
        self.assertIn("Initialized MCDK", result.stdout)

    def test_init_generates_mod_id_from_name_in_place(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            result = subprocess.run(
                [
                    str(SDK_DIR / "bin" / "mcdk"),
                    "init",
                    "Honda CB Icikiwir",
                    "--yes",
                    "--in-place",
                    "--out",
                    temp_dir,
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            metadata = json.loads((pathlib.Path(temp_dir) / "metadata.json").read_text(encoding="utf-8"))
        self.assertEqual(metadata["mod_id"], "honda_cb_icikiwir")
        self.assertIn("Initialized MCDK", result.stdout)


if __name__ == "__main__":
    unittest.main()

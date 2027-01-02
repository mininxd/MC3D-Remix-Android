import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest
import uuid
import zipfile

SDK_DIR = pathlib.Path(__file__).resolve().parents[1]
TOOLS_DIR = SDK_DIR / "tools"
sys.path.insert(0, str(TOOLS_DIR))

from mcdk_cli import generate_mod_id
from validate_mod import validate_mod_dir


class ModIdTests(unittest.TestCase):
    def test_standalone_components(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = pathlib.Path(temp_dir)
            (root / "metadata.json").write_text(json.dumps({
                "mod_id": "lamps", "mod_name": "Lamps", "author": "Test", "version": "1.0.0",
                "description": "Per-car lamp components", "sdk_ver": "0.1.34",
            }))
            (root / "lamp.obj").write_text("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n")
            source = """mc3.car.register_vehicle({id='car',name='Car',class='Tuner',obj='lamp.obj'})
                mc3.car.set_component('car',{id='lamp',obj='lamp.obj',state='headlights',emission=1.5,scale=.2})
                mc3.car.set_detail_position('car','lamp',0,.5,-2)
            """
            script = root / "main.lua"
            script.write_text(source)
            self.assertEqual(validate_mod_dir(root)[0], [])
            script.write_text(source.replace("{id='lamp',obj='lamp.obj',state='headlights',emission=1.5,scale=.2}", "component"))
            self.assertEqual(validate_mod_dir(root)[0], [])
            for old, new, message in [("obj='lamp.obj',state", "obj='missing.obj',state", "OBJ"),
                                      ("state='headlights'", "state='beam'", "state"),
                                      ("scale=.2", "scale=0", "scale"),
                                      ("scale=.2", "x=11", "x outside")]:
                script.write_text(source.replace(old, new))
                self.assertTrue(any(message in e for e in validate_mod_dir(root)[0]))

    def test_cruise_drive_profile(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = pathlib.Path(temp_dir)
            (root / 'metadata.json').write_text(json.dumps({
                'mod_id': 'drive', 'mod_name': 'Drive', 'author': 'Test', 'version': '1.0.0',
                'description': 'Handling profiles', 'sdk_ver': '0.1.33', 'entry': 'main.lua',
            }))
            script = root / 'main.lua'
            fields = 'vehicle_class=1,top=180,accel=5,brake=9,drag=1e-3,grip=.8,loss=.75'
            for target, extra, bad in [('car.id', ',traffic_speed=90', ''), ('"active"', ',wheelbase=3', ''),
                                       ('0', ',traffic_speed=90', 'traffic_speed'), ('id', ',wheelbase=6', 'wheelbase'),
                                       ('id', ',steering=66', 'steering')]:
                script.write_text(f'mc3.player.vehicle_profile({target},{{{fields}{extra}}})')
                errors = validate_mod_dir(root)[0]
                if bad:
                    self.assertTrue(any(bad in e for e in errors), errors)
                else:
                    self.assertEqual(errors, [])
            script.write_text('mc3.player.vehicle_profile(0,nil)\nmc3.player.vehicle_profile(id,profile)\n'
                              '-- mc3.player.vehicle_profile(0,{vehicle_class=6})')
            self.assertEqual(validate_mod_dir(root)[0], [])

    def test_appearance_validation_and_packaging(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod = pathlib.Path(temp_dir) / "racer"
            mod.mkdir()
            (mod / "metadata.json").write_text(json.dumps({
                "mod_id": "racer", "mod_name": "Racer", "author": "Test",
                "description": "Appearance fixture", "version": "1.0.0", "sdk_ver": "0.1.32",
            }))
            (mod / "car.obj").write_text(
                "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl body\nf 1/1 2/1 3/1\n"
                "usemtl trim\ng kit\nf 1 2 3\ng wheel\nf 1 2 3\ng rim\nf 1 2 3\n"
            )
            source = """mc3.car.register_vehicle({
                id='racer', name='Racer', class='Tuner', obj='car.obj',
                customization='appearance', paint_name='body', wheels={{groups='wheel',radius=.5}},
                appearance={secondary_name='trim',nos=true,textures={body='race.bgra'},options={
                    {category='wheels',id='sport',groups='rim'},
                    {category='spoiler',id='wing',groups='kit',price=300},
                    {category='nitro',id='race',bottles=3},
                    {category='livery',id='race',material_name='body',texture='race.bgra'}
                }}
            })"""
            entry = mod / "main.lua"
            texture = mod / "race.bgra"
            texture.write_bytes(bytes(16))
            for old, new, message in [
                ("groups='kit'", "groups='kit lost'", "missing OBJ group"),
                ("groups='kit'", "groups='rim'", "duplicate attachment"),
                ("groups='rim'", "groups='rim kit'", "one group per replacement wheel"),
                ("textures={body=", "textures={['trim']=", "missing texture coordinates"),
                ("textures={body=", "textures={['missing']=", "missing OBJ material"),
                ("body='race.bgra'", "body='absent.bgra'", "invalid vehicle texture"),
                ("material_name='body'", "material_name='trim'", "missing texture coordinates"),
                ("material_name='body'", "material_name='missing'", "missing OBJ material"),
                ("secondary_name='trim'", "secondary_name='body'", "different materials"),
                ("race.bgra", "../race.bgra", "invalid vehicle texture"),
                ("price=300", "price=1.5", "invalid price"),
                ("bottles=3", "bottles=11", "invalid nitro bottles"),
            ]:
                with self.subTest(message=message):
                    entry.write_text(source.replace(old, new))
                    self.assertIn(message, "\n".join(validate_mod_dir(mod)[0]))
            entry.write_text(source)
            texture.write_bytes(bytes(36))
            self.assertIn("BGRA8", "\n".join(validate_mod_dir(mod)[0]))
            texture.write_bytes(bytes(16))
            (mod / "appearance-4294967295.dat").write_text("player data")
            (mod / ".appearance-4294967295.dat.tmp").write_text("pending write")
            self.assertEqual(validate_mod_dir(mod)[0], [])
            archive = mod.parent / "racer.zip"
            subprocess.run([sys.executable, TOOLS_DIR / "build_mod.py", mod, "--no-convert-obj", "--output", archive],
                           check=True, capture_output=True)
            with zipfile.ZipFile(archive) as package:
                self.assertEqual(set(package.namelist()), {"racer/metadata.json", "racer/main.lua",
                                                          "racer/race.bgra", "racer/car.obj"})

    def test_cruise_actor_and_control_assets(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = pathlib.Path(temp_dir)
            (root / "metadata.json").write_text(json.dumps({
                "mod_id": "cruise", "mod_name": "Cruise", "author": "Test",
                "description": "Cruise assets", "version": "1.0.0",
            }))
            icon, sound, model = root / "arrow.rgba", root / "line.pcm", root / "rider.m3a"
            icon.write_bytes(bytes(65536))
            sound.write_bytes(bytes(960000))
            for magic, stride in [(b"M3A1", 8), (b"M3A2", 12)]:
                data = struct.pack("<4s4I3H", magic, 3, 3, 1, 1, 0, 1, 2) + bytes(3 * (stride + 6) + 4)
                model.write_bytes(data)
                self.assertEqual(validate_mod_dir(root)[0], [])
                for bad in (data[:10], data[:-1], data[:20] + b"\x03" + data[21:],
                            data[:26] + struct.pack("<f", float("nan")) + data[30:]):
                    model.write_bytes(bad)
                    self.assertIn(model.name, validate_mod_dir(root)[0][0])
            model.unlink()
            sound.write_bytes(b"\0")
            icon.write_bytes(bytes(65535))
            self.assertEqual(len(validate_mod_dir(root)[0]), 2)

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

    def test_generate_mod_id_returns_lowercase_uuid4(self):
        value = generate_mod_id()
        parsed = uuid.UUID(value)
        self.assertEqual(parsed.version, 4)
        self.assertEqual(value, str(parsed))
        self.assertNotEqual(value, generate_mod_id())

    def test_validator_accepts_uuid4_and_optional_categories(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_id": str(uuid.uuid4()),
                    "mod_name": "Honda CB",
                    "description": "Motorcycle mod",
                    "author": "Test",
                    "version": "1.0.0",
                    "category": "vehicle",
                    "sub_category": "bike",
                }),
                encoding="utf-8",
            )
            errors, _, _ = validate_mod_dir(mod_dir)
        self.assertEqual(errors, [])

    def test_validator_rejects_invalid_category_fields(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            mod_dir = pathlib.Path(temp_dir)
            (mod_dir / "metadata.json").write_text(
                json.dumps({
                    "mod_id": str(uuid.uuid4()),
                    "mod_name": "Honda CB",
                    "description": "Motorcycle mod",
                    "author": "Test",
                    "version": "1.0.0",
                    "category": "Vehicle",
                    "sub_category": "",
                }),
                encoding="utf-8",
            )
            errors, _, _ = validate_mod_dir(mod_dir)
        self.assertTrue(any("'category'" in error for error in errors))
        self.assertTrue(any("'sub_category'" in error for error in errors))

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

    def test_init_generates_uuid4_mod_id_and_omits_empty_categories(self):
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
        parsed = uuid.UUID(metadata["mod_id"])
        self.assertEqual(parsed.version, 4)
        self.assertEqual(metadata["mod_id"], str(parsed))
        self.assertNotIn("category", metadata)
        self.assertNotIn("sub_category", metadata)
        self.assertIn("Initialized MCDK", result.stdout)

    def test_init_accepts_optional_categories_and_in_place_uuid4(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            result = subprocess.run(
                [
                    str(SDK_DIR / "bin" / "mcdk"),
                    "init",
                    "Honda CB Icikiwir",
                    "--yes",
                    "--in-place",
                    "--category",
                    "Vehicle",
                    "--sub-category",
                    "Bike",
                    "--out",
                    temp_dir,
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            metadata = json.loads((pathlib.Path(temp_dir) / "metadata.json").read_text(encoding="utf-8"))
        parsed = uuid.UUID(metadata["mod_id"])
        self.assertEqual(parsed.version, 4)
        self.assertEqual(metadata["mod_id"], str(parsed))
        self.assertEqual(metadata["category"], "vehicle")
        self.assertEqual(metadata["sub_category"], "bike")
        self.assertIn("Initialized MCDK", result.stdout)


if __name__ == "__main__":
    unittest.main()

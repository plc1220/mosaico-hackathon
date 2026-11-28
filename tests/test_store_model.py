"""Run with python3 tests/test_store_model.py after the first ESP-IDF reconfigure."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
COMPONENT = ROOT / "components/app_hello"
COMPILER = ROOT / "tools/catalog.py"


def package(app_id, pages=1):
    return {
        "id": app_id, "version": "1.9.0", "title": "Field Notes",
        "author": "Explorer", "description": "Open your notes.",
        "pages": [{"id": f"page-{n}", "title": "First edition", "lines": ["Find a leaf.", "Describe it."],
                   "actions": [{"label": "Finish", "target": "@exit"}]} for n in range(pages)]
    }


def main():
    gsp = Path(os.getenv("ESP_GSP_COMPONENT_DIR", ROOT / "managed_components/espressif__esp-gsp"))
    with tempfile.TemporaryDirectory(prefix="explorer-store-test-") as temporary:
        temp = Path(temporary)
        catalog = temp / "packages"
        catalog.mkdir()
        (catalog / "field-notes.json").write_text(json.dumps(package("field-notes")))
        def compile_catalog(command, output):
            subprocess.run([sys.executable, str(COMPILER), "--catalog", str(catalog), command, str(output)], check=True)
        compile_catalog("generate", temp / "catalog_default.h")
        (catalog / "field-notes.json").unlink()
        for n in range(8):
            (catalog / f"eight-{n}.json").write_text(json.dumps(package(f"eight-{n}", 8)))
        largest = temp / "largest.lxpk"
        compile_catalog("pack", largest)
        binary = temp / "store-model-test"
        subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I", str(temp), "-I", str(gsp / "include"), "-I", str(COMPONENT / "include"),
                        str(ROOT / "tests/store_model_test.c"), str(COMPONENT / "explorer_store.c"),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary), str(largest)], check=True)


if __name__ == "__main__":
    main()

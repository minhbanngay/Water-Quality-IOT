"""OneWire 2.3.8 dùng giới hạn chân đầu ra ESP32 đời đầu cho cả ESP32-S3."""
from pathlib import Path

Import("env")

# Chỉ sửa bản phụ thuộc trong môi trường PlatformIO của dự án, sau khi cài thư viện.
header = Path(env.subst("$PROJECT_LIBDEPS_DIR/$PIOENV")) / "OneWire/util/OneWire_direct_gpio.h"
original = b"if ( digitalPinIsValid(pin) && pin <= 33 ) // pins above 33 can be only inputs"
fixed = b"if (digitalPinCanOutput(pin)) // ESP32-S3: GPIO38 supports output"
source = header.read_bytes()
if source.count(original) == 1:
    header.write_bytes(source.replace(original, fixed))
elif fixed not in source:
    raise RuntimeError("Unexpected OneWire GPIO implementation. Check OneWire 2.3.8.")

import bisect
import argparse
import re
from pathlib import Path

import numpy as np
# import open3d as o3d
# import matplotlib.pyplot as plt

convert_to_mm = True


def plot_3d(x, y, z):
    # 3D plot
    fig = plt.figure()
    ax = fig.add_subplot(111, projection='3d')

    ax.scatter(x, y, z, s=10)

    ax.set_xlabel("X")
    ax.set_ylabel("Y")
    ax.set_zlabel("Z")
    ax.set_title("3D Point Cloud (Range + Encoder Angle)")

    plt.show()

def write_ply(vertices, file_name):
    with open(file_name, "w") as f:
        f.write("ply\n")
        f.write("format ascii 1.0\n")
        f.write(f"element vertex {len(vertices)}\n")
        f.write("property float x\n")
        f.write("property float y\n")
        f.write("property float z\n")
        f.write("end_header\n")

        for vertex in vertices:
            f.write(f"{vertex[0]} {vertex[1]} {vertex[2]}\n")

    print(f"File '{file_name}' successfully created!")


def read_measurements(file_path):
    # Firmware since roadmap 1.4 (lib/SampleFormat), after an optional monitor time prefix:
    # "S,<seq>,<t_req_ms>,<t_rx_ms>,<enc_before>,<enc_after>,<tic_pos>,<dist_mm>,<quality>"
    s_line_pattern = re.compile(r"(?:^|\s)S,\d+,\d+,\d+,(-?\d+),(-?\d+),-?\d+,(\d+),-?\d+\s*$")
    # Firmware 1.1-1.3: "# M seq=.. t=.. dist_mm=<mm> aux=.. func=.. enc=<count>"
    sample_pattern = re.compile(r"# M .*\bdist_mm=(\d+)\b.*\benc=(-?\d+)")
    legacy_pattern = re.compile(r"([\d.]+)\s+Enc:\s+(-?\d+)")
    distance_pattern = re.compile(r"[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?")
    encoder_pattern = re.compile(r"Encoder position:\s*(-?\d+)")
    legacy_measurements = []
    distance_lines = []
    encoder_positions = []

    with open(file_path, "r") as f:
        for line_number, line in enumerate(f):
            s_match = s_line_pattern.search(line)
            if s_match:
                # Angle from enc_after (the end of the measurement window).
                legacy_measurements.append((int(s_match.group(3)) / 1000.0, int(s_match.group(2))))
                continue

            sample_match = sample_pattern.search(line)
            if sample_match:
                legacy_measurements.append(
                    (int(sample_match.group(1)) / 1000.0, int(sample_match.group(2)))
                )
                continue

            legacy_match = legacy_pattern.search(line)
            if legacy_match:
                legacy_measurements.append(
                    (float(legacy_match.group(1)), int(legacy_match.group(2)))
                )
                continue

            encoder_match = encoder_pattern.search(line)
            if encoder_match:
                encoder_positions.append((line_number, int(encoder_match.group(1))))

            value = line.strip()
            if distance_pattern.fullmatch(value):
                distance_lines.append((line_number, float(value)))

    if legacy_measurements:
        return legacy_measurements

    if not distance_lines or not encoder_positions:
        raise ValueError(f"No distance/encoder measurements found in '{file_path}'")

    encoder_line_numbers = [line_number for line_number, _ in encoder_positions]
    measurements = []
    for line_number, distance in distance_lines:
        nearest_index = bisect.bisect_left(encoder_line_numbers, line_number)
        if nearest_index == len(encoder_positions):
            nearest_index -= 1
        elif nearest_index > 0:
            previous_distance = line_number - encoder_line_numbers[nearest_index - 1]
            next_distance = encoder_line_numbers[nearest_index] - line_number
            if previous_distance <= next_distance:
                nearest_index -= 1

        measurements.append((distance, encoder_positions[nearest_index][1]))

    return measurements


def main():
    parser = argparse.ArgumentParser(
        description="Convert distance and encoder measurements to a PLY point cloud."
    )
    parser.add_argument(
        "file_path",
        nargs="?",
        type=Path,
        default=Path("logs/device-monitor-261020-144322.log"),
        help="input measurement log",
    )
    parser.add_argument(
        "--angular-offset",
        type=float,
        default=0.0,
        help="angle offset in degrees to rotate the point cloud (default: 0)",
    )
    args = parser.parse_args()
    file_path = args.file_path
    file_name = f"{file_path.stem}.ply"

    measurements = read_measurements(file_path)
    distances = np.array([distance for distance, _ in measurements])
    enc_values = np.array([encoder for _, encoder in measurements])

    if convert_to_mm:
        distances *= 1000.0

    enc_resolution = 4096
    encoder_compensation = enc_resolution * 0.0345#0.0285
    angle_deg = (
        enc_values * (360.0 / (enc_resolution - encoder_compensation))
        + args.angular_offset
    )
    angle_rad = np.deg2rad(angle_deg)

    azimuth = 0.0
    x = distances * np.cos(angle_rad) * np.cos(azimuth)
    y = distances * np.cos(angle_rad) * np.sin(azimuth)
    z = distances * np.sin(angle_rad)

    points_vertices = np.vstack((x, y, z)).T
    write_ply(points_vertices, file_name)


if __name__ == "__main__":
    main()

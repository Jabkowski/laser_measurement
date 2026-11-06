import re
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

def write_ply(vertices):
    # Define the vertices of the triangle (x, y, z), example:
    # vertices = [
    #     [0.0, 0.0, 0.0], # Vertex 1
    #     [1.0, 0.0, 0.0], # Vertex 2
    #     [0.5, 1.0, 0.0]  # Vertex 3
    # ]

    # Define the faces
    faces = [
        [0, 1, 2] # Uses the 0th, 1st, and 2nd vertices
    ]

    # Write the PLY file in ASCII format
    with open("garderoba_1_comp.ply", "w") as f:
        # 1. Write the PLY header
        f.write("ply\n")
        f.write("format ascii 1.0\n")
        f.write(f"element vertex {len(vertices)}\n")
        f.write("property float x\n")
        f.write("property float y\n")
        f.write("property float z\n")
        f.write(f"element face {len(faces)}\n")
        f.write("property list uchar int vertex_indices\n")
        f.write("end_header\n")

        # 2. Write the vertex coordinates
        for vertex in vertices:
            f.write(f"{vertex[0]} {vertex[1]} {vertex[2]}\n")

        # 3. Write the face indices
        for face in faces:
            # '3' denotes the number of vertices in this face (a triangle)
            f.write(f"3 {face[0]} {face[1]} {face[2]}\n")

    print("File 'garderoba_1_comp.ply' successfully created!")

# file path
file_path = "results/garderoba_1.txt"

distances = []
enc_values = []

# regex to extract: distance, enc
pattern = r"([\d.]+)\s+Enc:\s+(\d+)"

with open(file_path, "r") as f:
    for line in f:
        match = re.search(pattern, line)
        if match:
            dist = float(match.group(1))
            enc = int(match.group(2))
            if convert_to_mm:
                dist *= 1000.0
            distances.append(dist)
            enc_values.append(enc)

# convert to numpy
distances = np.array(distances)
enc_values = np.array(enc_values)

# encoder -> angle in radians
enc_resolution = 4096  # counts per revolution
encoder_compensation = enc_resolution * 0.0285  # adjust if needed

angle_deg = enc_values * (360.0 / (enc_resolution-encoder_compensation))  # convert to degrees
angle_rad = np.deg2rad(angle_deg)

# azimuth is fixed = 0
azimuth = 0.0

# spherical -> cartesian
x = distances * np.cos(angle_rad) * np.cos(azimuth)
y = distances * np.cos(angle_rad) * np.sin(azimuth)  # will be all zeros
z = distances * np.sin(angle_rad)

# Create PLY file with open3d
points_vertices = np.vstack((x, y, z)).T
write_ply(points_vertices)

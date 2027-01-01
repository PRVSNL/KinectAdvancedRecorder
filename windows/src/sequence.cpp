#include "sequence.h"
#include "version.h"
#include <cstring>
static const char* SCRIPT = R"PY(# Plays this folder's point clouds in Blender (3.2 or newer).
# In Blender: open the Scripting workspace, press Open, pick this file, press Run (the play button).
# Run it again after you reopen a saved .blend file. For rendering, turn on Render > Lock Interface.
import bpy, os, numpy as np
from bpy.app.handlers import persistent

POINT_SIZE = 0.003      # radius of one point, in metres
START = 1               # timeline frame of the first point cloud
FPS = @FPS@
COUNT = @COUNT@
PATTERN = "@NAME@_%05d.ply"

def folder():
    text = getattr(getattr(bpy.context, "space_data", None), "text", None)
    for p in (text.filepath if text else "", globals().get("__file__", "")):
        d = os.path.dirname(bpy.path.abspath(p)) if p else ""
        if d and os.path.exists(os.path.join(d, PATTERN % 1)):
            return d
    return r"""@DIR@"""

FOLDER = folder()

def read(n):
    with open(os.path.join(FOLDER, PATTERN % n), "rb") as f:
        count = 0
        while True:
            line = f.readline().strip()
            if line.startswith(b"element vertex"):
                count = int(line.split()[-1])
            if line == b"end_header" or not line:
                break
        d = np.frombuffer(f.read(count * 15), dtype=[("p", "<f4", 3), ("c", "u1", 3)])
    c = d["c"].astype(np.float32) / 255
    c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)      # Blender works in linear color
    return d["p"], np.hstack([c, np.ones((len(c), 1), np.float32)]).astype(np.float32)

def show(mesh, n):
    p, c = read(n)
    mesh.clear_geometry()
    mesh.vertices.add(len(p))
    mesh.vertices.foreach_set("co", p.ravel())
    a = mesh.attributes.get("Col") or mesh.attributes.new("Col", "FLOAT_COLOR", "POINT")
    a.data.foreach_set("color", c.ravel())
    mesh.update()

def material():
    m = bpy.data.materials.new("Kinect points")
    m.use_nodes = True
    t = m.node_tree
    t.nodes.clear()
    a, e, o = (t.nodes.new(k) for k in ("ShaderNodeAttribute", "ShaderNodeEmission", "ShaderNodeOutputMaterial"))
    a.attribute_name = "Col"
    a.location, e.location, o.location = (-400, 0), (-200, 0), (0, 0)
    t.links.new(a.outputs["Color"], e.inputs["Color"])
    t.links.new(e.outputs[0], o.inputs["Surface"])
    return m

def points(obj, mat):
    g = bpy.data.node_groups.new("Kinect points", "GeometryNodeTree")
    if hasattr(g, "interface"):
        g.interface.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry")
        g.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
    else:
        g.inputs.new("NodeSocketGeometry", "Geometry")
        g.outputs.new("NodeSocketGeometry", "Geometry")
    i, p, s, o = (g.nodes.new(k) for k in ("NodeGroupInput", "GeometryNodeMeshToPoints", "GeometryNodeSetMaterial", "NodeGroupOutput"))
    i.location, p.location, s.location, o.location = (-400, 0), (-200, 0), (0, 0), (200, 0)
    p.inputs["Radius"].default_value = POINT_SIZE
    s.inputs["Material"].default_value = mat
    g.links.new(i.outputs[0], p.inputs["Mesh"])
    g.links.new(p.outputs[0], s.inputs["Geometry"])
    g.links.new(s.outputs[0], o.inputs[0])
    obj.modifiers.new("Kinect points", "NODES").node_group = g

mesh = bpy.data.meshes.new("Kinect points")
obj = bpy.data.objects.new("Kinect points", mesh)
bpy.context.scene.collection.objects.link(obj)
mat = material()
mesh.materials.append(mat)
points(obj, mat)
NAME = obj.name

@persistent
def kinect_points(scene, *_):
    o = bpy.data.objects.get(NAME)
    if o:
        show(o.data, max(1, min(COUNT, scene.frame_current - START + 1)))

for h in [h for h in bpy.app.handlers.frame_change_pre if h.__name__ == "kinect_points"]:
    bpy.app.handlers.frame_change_pre.remove(h)
bpy.app.handlers.frame_change_pre.append(kinect_points)

scene = bpy.context.scene
scene.render.fps = FPS
scene.render.fps_base = 1
scene.frame_start, scene.frame_end = START, START + COUNT - 1
scene.frame_set(START)
print("Loaded", COUNT, "point clouds from", FOLDER)
)PY";

std::string CloudWriter::frame(int n) const {
    char b[24];
    snprintf(b, 24, "_%05d.ply", n);
    return dir_ + (dir_.find('\\') != std::string::npos ? "\\" : "/") + name_ + b;
}

bool CloudWriter::start(const std::string& d, const std::string& n, int fps, int count, int axis,
                        std::string& err) {
    if (on_) {
        return false;
    }
    if (!plat::makeDir(d)) {
        err = "Could not create a folder there.";
        return false;
    }
    dir_ = d;
    name_ = n;
    fps_ = fps;
    axis_ = axis;
    next_ = 1;
    fail_ = false;
    end_ = false;
    q_.clear();
    writeScript(count);
    if (fail_) {
        err = "Could not write to that folder.";
        return false;
    }
    on_ = true;
    for (int i = 0; i < 3; i++) {
        th_.emplace_back([this] { loop(); });
    }
    return true;
}

void CloudWriter::writeScript(int count) {
    std::string s = SCRIPT;
    auto put = [&](const char* k, const std::string& v) {
        size_t i;
        while ((i = s.find(k)) != std::string::npos) {
            s.replace(i, strlen(k), v);
        }
    };
    put("@FPS@", std::to_string(fps_));
    put("@COUNT@", std::to_string(count));
    put("@NAME@", name_);
    put("@DIR@", dir_);
    script_ = dir_ + (dir_.find('\\') != std::string::npos ? "\\" : "/") + "load_in_blender.py";
    if (!plat::writeFile(script_, s.data(), s.size())) {
        fail_ = true;
    }
}

void CloudWriter::add(std::vector<Renderer::CloudPoint>&& v) {
    std::unique_lock<std::mutex> l(mx_);
    cv_.wait(l, [&] { return q_.size() < 6 || fail_; });
    q_.emplace_back(next_++, std::move(v));
    cv_.notify_all();
}

void CloudWriter::loop() {
    for (;;) {
        std::pair<int, std::vector<Renderer::CloudPoint>> j;
        {
            std::unique_lock<std::mutex> l(mx_);
            cv_.wait(l, [&] { return end_ || !q_.empty(); });
            if (q_.empty()) {
                return;
            }
            j = std::move(q_.front());
            q_.pop_front();
        }
        cv_.notify_all();
        if (fail_) {
            continue;
        }
        char h[400];
        int k = snprintf(h, 400,
                         "ply\nformat binary_little_endian 1.0\ncomment " APP_NAME " " APP_VERSION
                         ", metres, %s up, frame %d at %d fps\nelement vertex %zu\nproperty float "
                         "x\nproperty float y\nproperty float z\nproperty uchar red\nproperty uchar "
                         "green\nproperty uchar blue\nend_header\n",
                         axis_ ? "Y" : "Z", j.first, fps_, j.second.size());
        std::vector<uint8_t> b(k + j.second.size() * 15);
        memcpy(b.data(), h, k);
        uint8_t* o = b.data() + k;
        for (auto& p : j.second) {
            const float v[3] = { p.x, axis_ ? p.y : p.z, axis_ ? -p.z : p.y };
            memcpy(o, v, 12);
            o[12] = p.r;
            o[13] = p.g;
            o[14] = p.b;
            o += 15;
        }
        if (!plat::writeFile(frame(j.first), b.data(), b.size())) {
            fail_ = true;
        }
    }
}

bool CloudWriter::finish(int count) {
    if (!on_) {
        return false;
    }
    {
        std::lock_guard<std::mutex> l(mx_);
        end_ = true;
    }
    cv_.notify_all();
    for (auto& t : th_) {
        t.join();
    }
    th_.clear();
    on_ = false;
    if (count > 0) {
        writeScript(count);
    }
    return !fail_;
}

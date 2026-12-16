import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;

/**
 * W3DBones - lists which vertices of which mesh in a .w3d file are linked to which bone.
 *
 * Usage:
 *   java W3DBones <model.w3d> [options]
 *
 * Options:
 *   -s, --skeleton <file.w3d>  Skeleton (hierarchy) file to take bone names from.
 *                              Default: the hierarchy inside the model itself, or
 *                              <HierarchyName>.w3d from the HLOD, next to the model.
 *   -m, --mesh <text>          Only show meshes whose name contains <text>.
 *   -v, --verbose              Also print one line per vertex (index, bone, position).
 *   -h, --help                 Show this help.
 *
 * Exit code: 0 = all skin vertices linked, 2 = link problems found, 1 = usage/file error.
 *
 * Notes:
 *   - Skin meshes: each vertex has its own bone link (W3D_CHUNK_VERTEX_INFLUENCES).
 *   - Rigid meshes: the whole mesh follows one bone, set by the HLOD sub-object entry.
 *   - The Max/RenX exporter writes unlinked WWSkin vertices as bone 0 (the root),
 *     so vertices on bone 0 are flagged as possibly unlinked.
 *   - A second bone + weights (written by the Blender W3D exporter in the
 *     influence padding) are shown when present. The Generals engine ignores them.
 */
public class W3DBones {

    // Chunk IDs (from w3d_file.h)
    static final int CHUNK_MESH = 0x00000000;
    static final int CHUNK_VERTICES = 0x00000002;
    static final int CHUNK_VERTEX_INFLUENCES = 0x0000000E;
    static final int CHUNK_MESH_HEADER3 = 0x0000001F;
    static final int CHUNK_HIERARCHY = 0x00000100;
    static final int CHUNK_HIERARCHY_HEADER = 0x00000101;
    static final int CHUNK_PIVOTS = 0x00000102;
    static final int CHUNK_HLOD = 0x00000700;
    static final int CHUNK_HLOD_HEADER = 0x00000701;
    static final int CHUNK_HLOD_LOD_ARRAY = 0x00000702;
    static final int CHUNK_HLOD_SUB_OBJECT_ARRAY_HEADER = 0x00000703;
    static final int CHUNK_HLOD_SUB_OBJECT = 0x00000704;
    static final int CHUNK_HLOD_AGGREGATE_ARRAY = 0x00000705;

    static final int GEOMETRY_TYPE_MASK = 0x00FF0000;
    static final int GEOMETRY_TYPE_SKIN = 0x00020000;
    static final int NAME_LEN = 16;

    // ---------------------------------------------------------------- data

    static class Mesh {
        String meshName = "?", containerName = "";
        int attributes, numVerts;
        float[] positions;          // xyz triples
        int[] bone, xtraBone, weight, xtraWeight;
        boolean hasInfluences;

        String fullName() {
            return containerName.isEmpty() ? meshName : containerName + "." + meshName;
        }

        boolean isSkin() {
            return (attributes & GEOMETRY_TYPE_MASK) == GEOMETRY_TYPE_SKIN;
        }
    }

    static class SubObject {
        int lod, boneIndex;
        String name;
        boolean aggregate;
    }

    static class Model {
        List<Mesh> meshes = new ArrayList<>();
        String hierarchyName;             // from W3D_CHUNK_HIERARCHY_HEADER
        List<String> boneNames;           // from W3D_CHUNK_PIVOTS
        int[] parents;                    // pivot parent index (-1 = none)
        double[][] world;                 // per pivot: 3x4 bind-pose matrix, row-major
        String hlodName, hlodHierarchyName;
        List<SubObject> subObjects = new ArrayList<>();
        int animations;
    }

    // ---------------------------------------------------------------- parsing

    static String readName(ByteBuffer b, int len) {
        byte[] raw = new byte[len];
        b.get(raw);
        int n = 0;
        while (n < len && raw[n] != 0) n++;
        return new String(raw, 0, n, StandardCharsets.ISO_8859_1);
    }

    static Model parse(File f) throws IOException {
        ByteBuffer b = ByteBuffer.wrap(Files.readAllBytes(f.toPath())).order(ByteOrder.LITTLE_ENDIAN);
        Model m = new Model();
        while (b.remaining() >= 8) {
            int type = b.getInt();
            int size = b.getInt() & 0x7FFFFFFF;
            int start = b.position();
            int end = start + size;
            if (end > b.limit()) {
                warn("truncated chunk 0x" + Integer.toHexString(type) + " in " + f.getName());
                break;
            }
            switch (type) {
                case CHUNK_MESH: m.meshes.add(parseMesh(b, end)); break;
                case CHUNK_HIERARCHY: parseHierarchy(b, end, m); break;
                case CHUNK_HLOD: parseHlod(b, end, m); break;
                case 0x200: case 0x280: m.animations++; break; // (compressed) animation
                default: break;
            }
            b.position(end);
        }
        return m;
    }

    static Mesh parseMesh(ByteBuffer b, int end) {
        Mesh mesh = new Mesh();
        while (b.position() + 8 <= end) {
            int type = b.getInt();
            int size = b.getInt() & 0x7FFFFFFF;
            int start = b.position();
            int cend = Math.min(start + size, end);
            switch (type) {
                case CHUNK_MESH_HEADER3: {
                    b.getInt(); // version
                    mesh.attributes = b.getInt();
                    mesh.meshName = readName(b, NAME_LEN);
                    mesh.containerName = readName(b, NAME_LEN);
                    b.getInt(); // NumTris
                    mesh.numVerts = b.getInt();
                    break;
                }
                case CHUNK_VERTICES: {
                    int n = size / 12;
                    mesh.positions = new float[n * 3];
                    for (int i = 0; i < n * 3; i++) mesh.positions[i] = b.getFloat();
                    break;
                }
                case CHUNK_VERTEX_INFLUENCES: {
                    int n = size / 8;
                    mesh.hasInfluences = true;
                    mesh.bone = new int[n];
                    mesh.xtraBone = new int[n];
                    mesh.weight = new int[n];
                    mesh.xtraWeight = new int[n];
                    for (int i = 0; i < n; i++) {
                        mesh.bone[i] = b.getShort() & 0xFFFF;
                        mesh.xtraBone[i] = b.getShort() & 0xFFFF;
                        mesh.weight[i] = b.getShort() & 0xFFFF;
                        mesh.xtraWeight[i] = b.getShort() & 0xFFFF;
                    }
                    break;
                }
                default: break;
            }
            b.position(cend);
        }
        if (mesh.numVerts == 0 && mesh.positions != null) mesh.numVerts = mesh.positions.length / 3;
        return mesh;
    }

    static void parseHierarchy(ByteBuffer b, int end, Model m) {
        while (b.position() + 8 <= end) {
            int type = b.getInt();
            int size = b.getInt() & 0x7FFFFFFF;
            int cend = Math.min(b.position() + size, end);
            if (type == CHUNK_HIERARCHY_HEADER) {
                b.getInt(); // version
                m.hierarchyName = readName(b, NAME_LEN);
            } else if (type == CHUNK_PIVOTS) {
                int n = size / 60; // sizeof(W3dPivotStruct)
                m.boneNames = new ArrayList<>();
                m.parents = new int[n];
                m.world = new double[n][];
                for (int i = 0; i < n; i++) {
                    int p = b.position();
                    m.boneNames.add(readName(b, NAME_LEN));
                    int parent = b.getInt();
                    m.parents[i] = (parent < 0 || parent >= i) ? -1 : parent;
                    double tx = b.getFloat(), ty = b.getFloat(), tz = b.getFloat();
                    b.position(p + 44); // skip euler angles
                    double qx = b.getFloat(), qy = b.getFloat(), qz = b.getFloat(), qw = b.getFloat();
                    double[] local = fromQuatTrans(qx, qy, qz, qw, tx, ty, tz);
                    m.world[i] = m.parents[i] < 0 ? local : mul(m.world[m.parents[i]], local);
                    b.position(p + 60);
                }
            }
            b.position(cend);
        }
    }

    static void parseHlod(ByteBuffer b, int end, Model m) {
        int lod = 0;
        while (b.position() + 8 <= end) {
            int type = b.getInt();
            int size = b.getInt() & 0x7FFFFFFF;
            int cend = Math.min(b.position() + size, end);
            if (type == CHUNK_HLOD_HEADER) {
                b.getInt(); // version
                b.getInt(); // LodCount
                m.hlodName = readName(b, NAME_LEN);
                m.hlodHierarchyName = readName(b, NAME_LEN);
            } else if (type == CHUNK_HLOD_LOD_ARRAY || type == CHUNK_HLOD_AGGREGATE_ARRAY) {
                boolean agg = type == CHUNK_HLOD_AGGREGATE_ARRAY;
                while (b.position() + 8 <= cend) {
                    int st = b.getInt();
                    int ss = b.getInt() & 0x7FFFFFFF;
                    int send = Math.min(b.position() + ss, cend);
                    if (st == CHUNK_HLOD_SUB_OBJECT) {
                        SubObject so = new SubObject();
                        so.lod = agg ? -1 : lod;
                        so.aggregate = agg;
                        so.boneIndex = b.getInt();
                        so.name = readName(b, NAME_LEN * 2);
                        m.subObjects.add(so);
                    }
                    b.position(send);
                }
                if (!agg) lod++;
            }
            b.position(cend);
        }
    }

    // ---------------------------------------------------------------- math (3x4 matrices)

    static double[] fromQuatTrans(double x, double y, double z, double w, double tx, double ty, double tz) {
        return new double[] {
            1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),     tx,
            2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),     ty,
            2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y), tz };
    }

    static double[] mul(double[] a, double[] b) {
        double[] r = new double[12];
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 4; j++) {
                double v = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
                if (j == 3) v += a[i * 4 + 3];
                r[i * 4 + j] = v;
            }
        }
        return r;
    }

    static double[] apply(double[] m, double x, double y, double z) {
        return new double[] {
            m[0] * x + m[1] * y + m[2] * z + m[3],
            m[4] * x + m[5] * y + m[6] * z + m[7],
            m[8] * x + m[9] * y + m[10] * z + m[11] };
    }

    static double dist(double[] a, double[] b) {
        double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return Math.sqrt(dx * dx + dy * dy + dz * dz);
    }

    /** Distance from point p to segment a-b. */
    static double distSeg(double[] p, double[] a, double[] b) {
        double[] ab = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        double len2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
        if (len2 < 1e-12) return dist(p, a);
        double t = ((p[0] - a[0]) * ab[0] + (p[1] - a[1]) * ab[1] + (p[2] - a[2]) * ab[2]) / len2;
        t = Math.max(0, Math.min(1, t));
        return dist(p, new double[] {a[0] + ab[0] * t, a[1] + ab[1] * t, a[2] + ab[2] * t});
    }

    /** Skeleton used for closest-bone suggestions. */
    static List<String> skelNames;
    static int[] skelParents;
    static double[][] skelWorld;

    /** Bind-pose position of vertex v (skin vertices are stored relative to their bone). */
    static double[] worldPos(Mesh mesh, int v) {
        if (mesh.positions == null || v * 3 + 2 >= mesh.positions.length) return null;
        double x = mesh.positions[v * 3], y = mesh.positions[v * 3 + 1], z = mesh.positions[v * 3 + 2];
        if (mesh.bone == null || v >= mesh.bone.length) return new double[] {x, y, z};
        int bi = mesh.bone[v];
        if (skelWorld == null || bi >= skelWorld.length) return null;
        return apply(skelWorld[bi], x, y, z);
    }

    /** Suggests a bone for an unlinked vertex: majority bone of the nearest linked vertices + closest bones. */
    static String suggest(Mesh mesh, int v) {
        double[] p = worldPos(mesh, v);
        if (p == null || skelWorld == null) return "";
        StringBuilder sb = new StringBuilder();

        // 1) nearest linked neighbours in the same mesh
        final int K = 6;
        List<double[]> near = new ArrayList<>(); // {dist, bone}
        for (int u = 0; u < mesh.bone.length; u++) {
            int bu = mesh.bone[u];
            if (u == v || bu == 0 || bu >= skelWorld.length) continue;
            double[] q = worldPos(mesh, u);
            if (q == null) continue;
            near.add(new double[] {dist(p, q), bu});
        }
        near.sort((a, b) -> Double.compare(a[0], b[0]));
        Map<Integer, Integer> votes = new LinkedHashMap<>();
        for (int i = 0; i < Math.min(K, near.size()); i++) votes.merge((int) near.get(i)[1], 1, Integer::sum);
        int best = -1, bestVotes = 0;
        for (Map.Entry<Integer, Integer> e : votes.entrySet())
            if (e.getValue() > bestVotes) { best = e.getKey(); bestVotes = e.getValue(); }

        // 2) closest bones (distance to the bone segment pivot -> child pivot)
        int n = skelWorld.length;
        double[] boneDist = new double[n];
        for (int bi = 1; bi < n; bi++) {
            double[] a = {skelWorld[bi][3], skelWorld[bi][7], skelWorld[bi][11]};
            double d = dist(p, a);
            for (int c = 0; c < n; c++) {
                if (skelParents[c] != bi) continue;
                double[] b = {skelWorld[c][3], skelWorld[c][7], skelWorld[c][11]};
                d = Math.min(d, distSeg(p, a, b));
            }
            boneDist[bi] = d;
        }
        List<Integer> order = new ArrayList<>();
        for (int bi = 1; bi < n; bi++) order.add(bi);
        order.sort((a, b) -> Double.compare(boneDist[a], boneDist[b]));

        if (best >= 0)
            sb.append(String.format(Locale.ROOT, "  -> link to %s   (%d of %d nearest linked vertices use it",
                    skelNames.get(best), bestVotes, Math.min(K, near.size())))
              .append(String.format(Locale.ROOT, ", nearest is %.3f away)", near.get(0)[0]));
        sb.append("\n                closest bones: ");
        for (int i = 0; i < Math.min(3, order.size()); i++) {
            int bi = order.get(i);
            if (i > 0) sb.append(", ");
            sb.append(String.format(Locale.ROOT, "%s (%.3f)", skelNames.get(bi), boneDist[bi]));
        }
        return sb.toString();
    }

    // ---------------------------------------------------------------- output

    static void warn(String s) {
        System.err.println("WARNING: " + s);
    }

    static String ranges(List<Integer> idx) {
        StringBuilder sb = new StringBuilder();
        int i = 0;
        while (i < idx.size()) {
            int a = idx.get(i), j = i;
            while (j + 1 < idx.size() && idx.get(j + 1) == idx.get(j) + 1) j++;
            if (sb.length() > 0) sb.append(", ");
            sb.append(a);
            if (j > i) sb.append('-').append(idx.get(j));
            i = j + 1;
        }
        return sb.toString();
    }

    static String boneLabel(int idx, List<String> names) {
        String name = (names != null && idx < names.size()) ? names.get(idx)
                : (names != null ? "!! INVALID (skeleton has " + names.size() + " bones)" : "");
        return String.format(Locale.ROOT, "%3d %s", idx, name);
    }

    static String describeVerts(Mesh mesh, List<Integer> idx, boolean withSuggestion) {
        StringBuilder sb = new StringBuilder("      indices: " + ranges(idx));
        if (mesh.positions != null) {
            int max = Math.min(idx.size(), 30);
            sb.append("\n      vertex  position (x, y, z)").append(idx.size() > max ? "   (first " + max + ")" : "");
            for (int i = 0; i < max; i++) {
                int v = idx.get(i);
                if (v * 3 + 2 >= mesh.positions.length) break;
                sb.append(String.format(Locale.ROOT, "\n      %5d  (%.4f, %.4f, %.4f)", v,
                        mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]));
                if (withSuggestion) {
                    String sug = suggest(mesh, v);
                    if (!sug.isEmpty()) sb.append("\n             ").append(sug.trim());
                }
            }
        }
        return sb.toString();
    }

    static String listBones(List<String> names) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < names.size(); i++) sb.append(String.format(Locale.ROOT, "  %3d %s%n", i, names.get(i)));
        return sb.toString();
    }

    static File findSkeleton(File model, String hierName) {
        File dir = model.getAbsoluteFile().getParentFile();
        if (dir == null || hierName == null || hierName.isEmpty()) return null;
        File[] files = dir.listFiles();
        if (files == null) return null;
        String want = (hierName + ".w3d").toLowerCase(Locale.ROOT);
        for (File c : files) if (c.getName().toLowerCase(Locale.ROOT).equals(want)) return c;
        for (File c : files) if (c.getName().toLowerCase(Locale.ROOT).endsWith(want)) return c; // e.g. "copy-of-XX_SKL.w3d"
        return null;
    }

    static void usage() {
        System.out.println("Usage: java W3DBones <model.w3d> [-s skeleton.w3d] [-m meshfilter] [-v]");
        System.out.println("  -s, --skeleton <file>  skeleton .w3d for bone names (default: auto from HLOD)");
        System.out.println("  -m, --mesh <text>      only meshes whose name contains <text>");
        System.out.println("  -v, --verbose          one line per vertex");
    }

    public static void main(String[] args) throws IOException {
        String modelPath = null, skelPath = null, meshFilter = null;
        boolean verbose = false;
        for (int i = 0; i < args.length; i++) {
            String a = args[i];
            switch (a) {
                case "-s": case "--skeleton": skelPath = args[++i]; break;
                case "-m": case "--mesh": meshFilter = args[++i].toUpperCase(Locale.ROOT); break;
                case "-v": case "--verbose": verbose = true; break;
                case "-h": case "--help": usage(); return;
                default:
                    if (modelPath == null) modelPath = a;
                    else { System.err.println("Unexpected argument: " + a); usage(); System.exit(1); }
            }
        }
        if (modelPath == null) { usage(); System.exit(1); }

        File modelFile = new File(modelPath);
        if (!modelFile.isFile()) { System.err.println("File not found: " + modelPath); System.exit(1); }
        Model model = parse(modelFile);

        // Resolve bone names
        List<String> boneNames = model.boneNames;
        skelNames = model.boneNames; skelParents = model.parents; skelWorld = model.world;
        String skelSource = boneNames != null ? "inside model (" + model.hierarchyName + ")" : null;
        File skelFile = null;
        if (skelPath != null) {
            skelFile = new File(skelPath);
        } else if (boneNames == null) {
            skelFile = findSkeleton(modelFile, model.hlodHierarchyName);
        }
        if (skelFile != null) {
            if (!skelFile.isFile()) {
                warn("skeleton not found: " + skelFile);
            } else {
                Model skel = parse(skelFile);
                if (skel.boneNames == null) warn(skelFile.getName() + " contains no hierarchy");
                else {
                    boneNames = skel.boneNames;
                    skelNames = skel.boneNames; skelParents = skel.parents; skelWorld = skel.world;
                    skelSource = skelFile.getName() + " (" + skel.hierarchyName + ")";
                }
            }
        }

        System.out.println("File:      " + modelFile.getName());
        if (model.hlodName != null)
            System.out.println("HLOD:      " + model.hlodName + "   hierarchy: "
                    + (model.hlodHierarchyName.isEmpty() ? "(none)" : model.hlodHierarchyName));
        if (boneNames != null)
            System.out.println("Skeleton:  " + skelSource + ", " + boneNames.size() + " bones");
        else
            System.out.println("Skeleton:  not found - showing bone indices only (use -s <skeleton.w3d>)");
        System.out.println();

        // HLOD sub-object -> bone (rigid attachment)
        Map<String, SubObject> subByName = new LinkedHashMap<>();
        for (SubObject so : model.subObjects) subByName.putIfAbsent(so.name.toUpperCase(Locale.ROOT), so);

        List<String> issues = new ArrayList<>();
        int skinChecked = 0;
        int shown = 0;
        for (Mesh mesh : model.meshes) {
            String full = mesh.fullName();
            if (meshFilter != null && !full.toUpperCase(Locale.ROOT).contains(meshFilter)) continue;
            shown++;
            SubObject so = subByName.get(full.toUpperCase(Locale.ROOT));

            System.out.println("Mesh " + full + "   [" + (mesh.isSkin() ? "SKIN" : "RIGID") + "]   "
                    + mesh.numVerts + " vertices");

            if (!mesh.isSkin() || !mesh.hasInfluences) {
                if (mesh.isSkin()) {
                    skinChecked++;
                    issues.add(full + ": skin mesh has NO vertex influences chunk - no vertex is linked to any bone.");
                }
                if (so != null)
                    System.out.println("  whole mesh attached to bone " + boneLabel(so.boneIndex, boneNames).trim()
                            + (so.aggregate ? "  (aggregate)" : "  (LOD " + so.lod + ")"));
                else
                    System.out.println("  not referenced by the HLOD");
                System.out.println();
                continue;
            }

            skinChecked++;
            int n = mesh.bone.length;
            if (n != mesh.numVerts)
                issues.add(full + ": " + n + " influences but " + mesh.numVerts
                        + " vertices - vertices without an influence entry are unlinked.");

            TreeMap<Integer, List<Integer>> byBone = new TreeMap<>();
            TreeMap<Integer, List<Integer>> byXtra = new TreeMap<>();
            for (int v = 0; v < n; v++) {
                byBone.computeIfAbsent(mesh.bone[v], k -> new ArrayList<>()).add(v);
                boolean hasXtra = mesh.xtraBone[v] != 0 || mesh.xtraWeight[v] != 0;
                if (hasXtra) byXtra.computeIfAbsent(mesh.xtraBone[v], k -> new ArrayList<>()).add(v);
            }

            int nameWidth = 3;
            for (int bi : byBone.keySet()) nameWidth = Math.max(nameWidth, boneLabel(bi, boneNames).length());
            for (Map.Entry<Integer, List<Integer>> e : byBone.entrySet()) {
                System.out.printf(Locale.ROOT, "  bone %-" + nameWidth + "s %5d verts : %s%n",
                        boneLabel(e.getKey(), boneNames), e.getValue().size(), ranges(e.getValue()));
            }
            List<Integer> unlinked = byBone.get(0);
            if (unlinked != null)
                issues.add(full + ": " + unlinked.size() + " UNLINKED vertices (on bone 0 / root - exporters write"
                        + " unlinked vertices this way, so they will not follow the animation):\n"
                        + describeVerts(mesh, unlinked, true));
            List<Integer> invalid = new ArrayList<>();
            if (boneNames != null)
                for (Map.Entry<Integer, List<Integer>> e : byBone.entrySet())
                    if (e.getKey() >= boneNames.size()) invalid.addAll(e.getValue());
            if (!invalid.isEmpty()) {
                java.util.Collections.sort(invalid);
                issues.add(full + ": " + invalid.size() + " vertices linked to a bone index that does not exist in "
                        + "the skeleton (" + boneNames.size() + " bones) - wrong skeleton or broken export:\n"
                        + describeVerts(mesh, invalid, false));
            }
            if (!byXtra.isEmpty()) {
                System.out.println("  secondary bone (Blender exporter, ignored by the Generals engine):");
                for (Map.Entry<Integer, List<Integer>> e : byXtra.entrySet())
                    System.out.printf(Locale.ROOT, "    bone %-" + nameWidth + "s %5d verts : %s%n",
                            boneLabel(e.getKey(), boneNames), e.getValue().size(), ranges(e.getValue()));
            }

            if (verbose) {
                System.out.println("  --- per vertex (index: bone, stored position) ---");
                for (int v = 0; v < n; v++) {
                    String pos = "";
                    if (mesh.positions != null && v * 3 + 2 < mesh.positions.length)
                        pos = String.format(Locale.ROOT, "(%.4f, %.4f, %.4f)",
                                mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]);
                    String xtra = (mesh.xtraBone[v] != 0 || mesh.xtraWeight[v] != 0)
                            ? String.format(Locale.ROOT, "  + %s (w %d/%d)",
                                    boneLabel(mesh.xtraBone[v], boneNames).trim(), mesh.weight[v], mesh.xtraWeight[v])
                            : "";
                    System.out.printf(Locale.ROOT, "  %5d: %-" + nameWidth + "s %s%s%n",
                            v, boneLabel(mesh.bone[v], boneNames), pos, xtra);
                }
            }
            System.out.println();
        }
        if (skinChecked > 0) {
            System.out.println("=== Link check ===");
            if (boneNames == null)
                System.out.println("  (skeleton not found: bone indices could not be validated, use -s <skeleton.w3d>)");
            if (issues.isEmpty()) {
                System.out.println("  OK - every vertex of every skin mesh is linked to a bone.");
            } else {
                for (String i : issues) System.out.println("  PROBLEM: " + i);
                System.out.println();
                System.out.println("  Fix: relink these vertices in Blender (vertex groups) or RenX (WWSkin > Link) and re-export.");
            }
            System.out.println();
        }
        if (!issues.isEmpty()) System.exit(2);

        if (shown == 0) {
            if (meshFilter != null) System.out.println("No mesh matches \"" + meshFilter + "\".");
            else if (model.animations > 0) System.out.println("No meshes: this is an animation file.");
            else if (model.boneNames != null) System.out.println("No meshes: this is a skeleton file. Bones:\n" + listBones(model.boneNames));
            else System.out.println("No meshes in this file.");
        }
    }
}

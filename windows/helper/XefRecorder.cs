// Records genuine .xef / .xrf files through the Kinect SDK 2.0 tooling API (Microsoft.Kinect.Tools),
// the same service Kinect Studio uses. Bound by reflection, so nothing from the SDK is redistributed.
// Usage: XefRecorder.exe <file> <color,ir,depth,body,bodyindex | rawir>   Stops when stdin closes.
using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;

static class XefRecorder {
    [DllImport("kernel32", CharSet = CharSet.Unicode)]
    static extern bool SetDllDirectory(string p);
    const BindingFlags PUB = BindingFlags.Public | BindingFlags.Static | BindingFlags.Instance;

    static void Say(string s) {
        Console.Out.WriteLine(s);
        Console.Out.Flush();
    }

    static string extra;

    static IEnumerable<string> Find() {
        var roots = new List<string>();
        if (!string.IsNullOrEmpty(extra) && extra != "-")
            roots.Add(extra);
        string e = Environment.GetEnvironmentVariable("KINECTSDK20_DIR");
        if (!string.IsNullOrEmpty(e))
            roots.Add(e);
        roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                               "Microsoft SDKs", "Kinect", "v2.0_1409"));
        roots.Add(AppDomain.CurrentDomain.BaseDirectory);
        foreach (string r in roots) {
            string[] f = new string[0];
            try {
                if (Directory.Exists(r))
                    f = Directory.GetFiles(r, "Microsoft.Kinect.Tools.dll", SearchOption.AllDirectories);
            } catch (Exception) {
            }
            foreach (string x in f.OrderBy(
                         p => p.IndexOf("x86", StringComparison.OrdinalIgnoreCase) >= 0 ? 1 : 0))
                yield return x;
        }
    }

    static Assembly Load() {
        foreach (string f in Find())
            try {
                try {
                    SetDllDirectory(Path.GetDirectoryName(f));
                } catch (Exception) {
                }
                Assembly a = Assembly.LoadFrom(f);
                a.GetType("Microsoft.Kinect.Tools.KStudio", true);
                return a;
            } catch (Exception) {
            }
        try {
            return Assembly.Load(
                "Microsoft.Kinect.Tools, Version=2.0.0.0, Culture=neutral, PublicKeyToken=31bf3856ad364e35");
        } catch (Exception) {
            return null;
        }
    }

    static object Get(object o, string n) {
        try {
            PropertyInfo p = o.GetType().GetProperty(n);
            return p == null ? null : p.GetValue(o, null);
        } catch (Exception) {
            return null;
        }
    }

    static object Static(Type t, string n) {
        FieldInfo f = t.GetField(n, PUB);
        if (f != null)
            return f.GetValue(null);
        PropertyInfo p = t.GetProperty(n, PUB);
        return p == null ? null : p.GetValue(null, null);
    }

    static object Call(object o, string n, params object[] a) {
        return o.GetType().GetMethod(n, a.Select(x => x.GetType()).ToArray()).Invoke(o, a);
    }

    static int Main(string[] a) {
        try {
            return Run(a);
        } catch (Exception e) {
            while (e is TargetInvocationException && e.InnerException != null)
                e = e.InnerException;
            Say("ERROR " + e.Message.Replace('\n', ' ').Replace('\r', ' '));
            return 1;
        }
    }

    static int Run(string[] a) {
        if (a.Length < 2) {
            Say("ERROR usage");
            return 1;
        }
        extra = a.Length > 2 ? a[2] : null;
        Assembly asm = Load();
        if (asm == null) {
            Say("NOSDK");
            return 3;
        }
        const string N = "Microsoft.Kinect.Tools.";
        Type ids = asm.GetType(N + "KStudioEventStreamDataTypeIds", true),
             sem = asm.GetType(N + "KStudioEventStreamSemanticIds");
        bool raw = a[1] == "rawir";
        object producer = sem == null ? null : Static(sem, "KinectDefaultSensorProducer");
        var stop = new ManualResetEvent(false);
        var th = new Thread(delegate() {
            try {
                while (Console.In.Read() >= 0) {
                }
            } catch (Exception) {
            }
            stop.Set();
        });
        th.IsBackground = true;
        th.Start();
        object client =
            asm.GetType(N + "KStudio", true).GetMethod("CreateClient", Type.EmptyTypes).Invoke(null, null);
        try {
            Call(client, "ConnectToService");
            Say("CONNECTED");
            var have = new Dictionary<Guid, Guid>();
            var want = a[1].Split(',').ToList();
            Guid key = (Guid)Static(ids, raw ? "RawIr" : "Depth");
            for (int i = 0; i < 50 && !have.ContainsKey(key);
                 i++) { // streams are announced shortly after connecting
                IEnumerable es = Get(client, "EventStreams") as IEnumerable;
                if (es != null)
                    foreach (object s in es.Cast<object>().ToArray()) {
                        if (!(Get(s, "IsRecordable") is bool) || !(bool)Get(s, "IsRecordable"))
                            continue;
                        Guid d = (Guid)Get(s, "DataTypeId"), m = (Guid)Get(s, "SemanticId");
                        if (producer == null || m.Equals(producer))
                            have[d] = m;
                    }
                if (!have.ContainsKey(key))
                    Thread.Sleep(100);
            }
            Type st = asm.GetType(N + "KStudioEventStreamSelectorCollection", true);
            object sel = Activator.CreateInstance(st);
            var used = new List<string>();
            Func<string, bool> add = delegate(string n) {
                object g = Static(ids, n);
                if (g == null || (have.Count > 0 && !have.ContainsKey((Guid)g)))
                    return false;
                MethodInfo two = st.GetMethod("Add", new[] { typeof(Guid), typeof(Guid) });
                if (two != null && have.Count > 0)
                    two.Invoke(sel, new[] { g, (object)have[(Guid)g] });
                else
                    st.GetMethod("Add", new[] { typeof(Guid) }).Invoke(sel, new[] { g });
                used.Add(n);
                return true;
            };
            if (raw) {
                if (!add("RawIr")) {
                    Say("ERROR This Kinect service does not offer the raw IR stream.");
                    return 1;
                }
                add("Calibration");
            } else {
                if (want.Contains("color") && !add("UncompressedColor"))
                    add("CompressedColor");
                if (want.Contains("ir"))
                    add("Ir");
                if (want.Contains("depth"))
                    add("Depth");
                if (want.Contains("body"))
                    add("Body");
                if (want.Contains("bodyindex"))
                    add("BodyIndex");
            }
            if (used.Count == 0) {
                Say("ERROR The Kinect service offers no recordable streams. Is the Kinect connected?");
                return 1;
            }
            Type ft = asm.GetType(N + "KStudioRecordingFlags");
            MethodInfo big = null, small = null;
            foreach (MethodInfo m in client.GetType().GetMethods().Where(x => x.Name == "CreateRecording")) {
                var p = m.GetParameters();
                if (p.Length == 4 && p[0].ParameterType == typeof(string) && p[1].ParameterType == st &&
                    p[2].ParameterType == typeof(uint) && p[3].ParameterType == ft)
                    big = m;
                if (p.Length == 2 && p[0].ParameterType == typeof(string) && p[1].ParameterType == st)
                    small = m;
            }
            object rec;
            string fl = "IgnoreOptionalStreams" + (raw ? ", XrfFileName" : "");
            if (big != null)
                rec = big.Invoke(client, new[] { a[0], sel, (object)1024u, Enum.Parse(ft, fl) });
            else
                rec = small.Invoke(client, new[] { a[0], sel });
            using (rec as IDisposable) {
                Call(rec, "Start");
                Say("STREAMS " + string.Join(",", used));
                DateTime t0 = DateTime.UtcNow;
                bool err = false;
                while (!stop.WaitOne(250)) {
                    object d = Get(rec, "Duration");
                    string state = Convert.ToString(Get(rec, "State"));
                    double sec = d is TimeSpan && ((TimeSpan)d).Ticks > 0
                        ? ((TimeSpan)d).TotalSeconds
                        : (DateTime.UtcNow - t0).TotalSeconds;
                    Say(string.Format(System.Globalization.CultureInfo.InvariantCulture,
                                      "REC {0:0.0} {1} {2}", sec,
                                      Convert.ToString(Get(rec, "FileSizeBytes")) ?? "0",
                                      Convert.ToString(Get(rec, "BufferInUseSizeMegabytes")) ?? "0"));
                    if (state == "Error") {
                        err = true;
                        break;
                    }
                    if (state == "Done" || state == "Stopped" || state == "Aborted")
                        break;
                }
                object x = Get(rec, "Error");
                if (!err) {
                    try {
                        Call(rec, "Stop");
                    } catch (Exception) {
                    }
                    Say("FLUSH");
                    for (int i = 0; i < 2400; i++) {
                        object b = Get(rec, "BufferInUseSizeMegabytes");
                        if (b == null || Convert.ToDouble(b) <= 0)
                            break;
                        Thread.Sleep(50);
                    }
                }
                if (err) {
                    Say("ERROR The Kinect recording service stopped. " + x);
                    return 1;
                }
            }
            try {
                Call(client, "DisconnectFromService");
            } catch (Exception) {
            }
            Say("DONE");
            return 0;
        } finally {
            IDisposable d = client as IDisposable;
            if (d != null)
                d.Dispose();
        }
    }
}

// Optional self-extracting delivery helper. The recorder itself is C++17/Qt/FFmpeg.
using System;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading.Tasks;
using System.Windows.Forms;

internal static class Setup
{
    private static string SafePath(string root, string relative)
    {
        string path = Path.GetFullPath(Path.Combine(root, relative));
        if (Path.IsPathRooted(relative) || !path.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Unsafe package path");
        return path;
    }
    internal static void Extract(string destination)
    {
        string target = Path.GetFullPath(destination).TrimEnd(Path.DirectorySeparatorChar);
        if (Directory.Exists(target) || File.Exists(target)) throw new IOException("请选择尚不存在的新目录，安装不会覆盖原有文件。");
        string parent = Path.GetDirectoryName(target);
        if (String.IsNullOrEmpty(parent)) throw new IOException("请选择有效的安装目录。");
        Directory.CreateDirectory(parent);
        string stage = Path.Combine(parent, Path.GetFileName(target) + ".install-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(stage);
        try
        {
            using (Stream payload = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
            using (ZipArchive archive = new ZipArchive(payload, ZipArchiveMode.Read))
            {
                foreach (ZipArchiveEntry entry in archive.Entries)
                {
                    string path = SafePath(stage, entry.FullName);
                    if (entry.FullName.EndsWith("/")) { Directory.CreateDirectory(path); continue; }
                    Directory.CreateDirectory(Path.GetDirectoryName(path));
                    using (Stream input = entry.Open())
                    using (FileStream output = new FileStream(path, FileMode.CreateNew, FileAccess.Write)) input.CopyTo(output);
                }
            }
            foreach (string line in File.ReadAllLines(Path.Combine(stage, "SHA256SUMS.txt")))
            {
                string[] fields = line.Split('\t');
                if (fields.Length != 2) throw new InvalidDataException("Invalid package manifest");
                using (SHA256 sha = SHA256.Create())
                using (FileStream input = File.OpenRead(SafePath(stage, fields[1])))
                {
                    string actual = BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
                    if (actual != fields[0]) throw new InvalidDataException("Package checksum mismatch: " + fields[1]);
                }
            }
            Directory.Move(stage, target);
        }
        finally { if (Directory.Exists(stage)) Directory.Delete(stage, true); }
    }
    [STAThread]
    private static int Main(string[] args)
    {
        if (args.Length == 2 && args[0] == "--extract")
        {
            try { Extract(args[1]); return 0; }
            catch (Exception error) { Console.Error.WriteLine(error.Message); return 1; }
        }
        Application.EnableVisualStyles();
        Form form = new Form { Text = "WPS Recorder 安装", Width = 740, Height = 260, StartPosition = FormStartPosition.CenterScreen, Font = new Font("Microsoft YaHei UI", 10), AutoScaleMode = AutoScaleMode.Dpi };
        Label hint = new Label { Text = "安装完整离线版（包含字幕与配音模型）。请选择新的安装目录。", Dock = DockStyle.Top, Height = 46 };
        TextBox folder = new TextBox { Text = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "WpsRecorder"), Dock = DockStyle.Top };
        Button browse = new Button { Text = "选择目录", Dock = DockStyle.Top, Height = 34 };
        Label status = new Label { Text = "无需管理员权限；不修改注册表。卸载时关闭程序并删除安装目录即可。", Dock = DockStyle.Fill, Padding = new Padding(0, 12, 0, 0) };
        Button install = new Button { Text = "安装", Dock = DockStyle.Bottom, Height = 40 };
        form.Padding = new Padding(18);
        form.Controls.Add(status); form.Controls.Add(browse); form.Controls.Add(folder); form.Controls.Add(hint); form.Controls.Add(install);
        bool busy = false; bool finished = false;
        form.FormClosing += delegate(object sender, FormClosingEventArgs e) { if (busy) e.Cancel = true; };
        browse.Click += delegate
        {
            using (FolderBrowserDialog picker = new FolderBrowserDialog())
            { if (picker.ShowDialog(form) == DialogResult.OK) folder.Text = Path.Combine(picker.SelectedPath, "WpsRecorder"); }
        };
        install.Click += async delegate
        {
            if (finished) { form.Close(); return; }
            busy = true; install.Enabled = false; browse.Enabled = false; folder.Enabled = false; status.Text = "正在解压并校验文件，请稍候……";
            string destination = folder.Text;
            try { await Task.Run(delegate { Extract(destination); }); status.Text = "安装完成。打开目录中的 wpsrecorder.exe 即可使用。"; finished = true; install.Text = "完成"; install.Enabled = true; }
            catch (Exception error) { status.Text = error.Message; install.Enabled = true; }
            finally { busy = false; browse.Enabled = true; folder.Enabled = true; }
        };
        Application.Run(form); return 0;
    }
}

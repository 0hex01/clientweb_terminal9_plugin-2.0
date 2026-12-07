import os
import subprocess
import tempfile
import unittest
from pathlib import Path


PLUGIN = Path(__file__).resolve().parents[1] / "clientweb-terminal9.bash"


class Terminal9PluginTests(unittest.TestCase):
    def setup_fake_tools(self, directory):
        root = Path(directory)
        launcher = root / "clientweb"
        launcher.write_text(
            "#!/bin/bash\n"
            'if [[ $1 == --normalize-target ]]; then printf "normalized:%s\\n" "$2"; '
            "else printf 'launcher'; printf ' <%s>' \"$@\"; printf '\\n'; fi\n",
            encoding="utf-8")
        launcher.chmod(0o755)
        (root / "clientweb-app.cpp").write_text("// source\n", encoding="utf-8")
        (root / "Makefile").write_text("# test fixture\n", encoding="utf-8")
        cef_dir = root / "cef"
        cef_dir.mkdir()
        (cef_dir / "cef_browser_helper.cpp").write_text(
            "// helper source\n", encoding="utf-8")
        module = root / "clientweb-native.so"
        module.write_bytes(b"test module")
        helper = root / "cef-browser-helper.bin"
        helper.write_bytes(b"test helper")
        helper.chmod(0o755)
        terminal9 = root / "terminal9"
        terminal9.write_text(
            "#!/bin/bash\n"
            'printf "plugin=%s\\nmodule_dir=%s\\nurl=%s\\nprivate=%s\\n" '
            '"$TERMINAL9_WINDOW_PLUGIN" "$TERMINAL9_NATIVE_PLUGIN_DIR" '
            '"$CLIENTWEB_INITIAL_URL" '
            '"$CLIENTWEB_INITIAL_PRIVATE"\n',
            encoding="utf-8")
        terminal9.chmod(0o755)
        return launcher, module, terminal9

    def invoke(self, *arguments, launcher=None, terminal9=None, extra_env=None):
        environment = os.environ.copy()
        for name in (
            "CLIENTWEB_PLUGIN_ROOT", "CLIENTWEB_LAUNCHER",
            "TERMINAL9_BINARY", "TERMINAL9_BIN",
            "TERMINAL9_NATIVE_PLUGIN_SUPPORTED", "TERMINAL9_PANE_SOCKET",
            "TERMINAL9_NATIVE_PLUGIN_DIR",
        ):
            environment.pop(name, None)
        environment["HOME"] = "/tmp/clientweb-terminal9-plugin-test-home"
        config = tempfile.TemporaryDirectory(prefix="clientweb-plugin-test-")
        self.addCleanup(config.cleanup)
        self.config_home = Path(config.name)
        environment["XDG_CONFIG_HOME"] = config.name
        if launcher:
            environment["CLIENTWEB_LAUNCHER"] = str(launcher)
        if terminal9:
            environment["TERMINAL9_BINARY"] = str(terminal9)
        if extra_env:
            environment.update(extra_env)
        return subprocess.run(
            ["bash", "--noprofile", "--norc", "-c",
             'source "$1"; shift; "$@"', "plugin-test", str(PLUGIN),
             *arguments],
            capture_output=True, text=True, env=environment, check=False)

    def test_clientweb_selects_native_module_and_initial_uri(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, module, terminal9 = self.setup_fake_tools(directory)
            result = self.invoke("clientweb", "https://example.com/a?b=c",
                                 launcher=launcher, terminal9=terminal9)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("plugin=clientweb\n", result.stdout)
        self.assertIn(
            f"module_dir={self.config_home / 'terminal9/plugins'}\n",
            result.stdout)
        self.assertIn("url=normalized:https://example.com/a?b=c\n", result.stdout)
        self.assertIn("private=0\n", result.stdout)

    def test_private_url_uses_embedded_ephemeral_clientweb(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, module, terminal9 = self.setup_fake_tools(directory)
            result = self.invoke("url", "private", "https://example.com",
                                 launcher=launcher, terminal9=terminal9)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("plugin=clientweb\n", result.stdout)
        self.assertIn(
            f"module_dir={self.config_home / 'terminal9/plugins'}\n",
            result.stdout)
        self.assertIn("url=normalized:https://example.com\n", result.stdout)
        self.assertIn("private=1\n", result.stdout)

    def test_search_opens_a_graphical_duckduckgo_page(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, terminal9 = self.setup_fake_tools(directory)
            result = self.invoke("clientweb", "--search", "solar", "panel",
                                 "guide", launcher=launcher, terminal9=terminal9)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(
            "url=https://duckduckgo.com/?q=solar+panel+guide\n", result.stdout)

    def test_empty_clientweb_opens_blank_graphical_workspace(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, terminal9 = self.setup_fake_tools(directory)
            result = self.invoke("clientweb", launcher=launcher,
                                 terminal9=terminal9)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("url=about:blank\n", result.stdout)
        self.assertIn("private=0\n", result.stdout)

    def test_old_terminal9_pane_requires_explicit_supported_binary(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, _ = self.setup_fake_tools(directory)
            result = self.invoke(
                "clientweb", "https://example.com", launcher=launcher,
                extra_env={"TERMINAL9_PANE_SOCKET": "/tmp/terminal9-pane.sock",
                           "TERMINAL9_BIN": "/usr/bin/terminal9",
                           "HOME": directory})

        self.assertEqual(result.returncode, 127)
        self.assertIn("Terminal9 2.8.5 or newer", result.stderr)

    def test_native_plugin_wiring_is_display_backend_agnostic(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, module, terminal9 = self.setup_fake_tools(directory)
            result = self.invoke(
                "clientweb", "https://example.com", launcher=launcher,
                terminal9=terminal9,
                extra_env={"XDG_SESSION_TYPE": "wayland",
                           "WAYLAND_DISPLAY": "wayland-test"})

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(
            f"module_dir={self.config_home / 'terminal9/plugins'}\n",
            result.stdout)
        self.assertTrue(
            (self.config_home / "terminal9/plugins/clientweb-native.so").is_file())
        self.assertTrue(
            (self.config_home / "terminal9/plugins/cef-browser-helper.bin").is_file())
        self.assertIn("url=normalized:https://example.com\n", result.stdout)

    def test_built_285_binary_beats_stale_binary_override(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, module, terminal9 = self.setup_fake_tools(directory)
            home = Path(directory) / "home"
            built_binary = home / "CascadeProjects/terminal9-2.8.5/terminal9"
            built_binary.parent.mkdir(parents=True)
            built_binary.symlink_to(terminal9)
            stale_binary = Path(directory) / "terminal9-2.8.4"
            stale_binary.write_text("#!/bin/bash\necho stale-binary\n",
                                   encoding="utf-8")
            stale_binary.chmod(0o755)
            result = self.invoke(
                "clientweb", "https://example.com", launcher=launcher,
                terminal9=stale_binary, extra_env={"HOME": str(home)})

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(
            f"module_dir={self.config_home / 'terminal9/plugins'}\n",
            result.stdout)
        self.assertNotIn("stale-binary", result.stdout)

    def test_current_native_host_overrides_stale_binary_override(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, module, terminal9 = self.setup_fake_tools(directory)
            stale_binary = Path(directory) / "terminal9-2.8.4"
            stale_binary.write_text("#!/bin/bash\necho stale-binary\n",
                                   encoding="utf-8")
            stale_binary.chmod(0o755)
            result = self.invoke(
                "clientweb", "https://example.com", launcher=launcher,
                terminal9=stale_binary,
                extra_env={"TERMINAL9_BIN": str(terminal9),
                           "TERMINAL9_NATIVE_PLUGIN_SUPPORTED": "1"})

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(
            f"module_dir={self.config_home / 'terminal9/plugins'}\n",
            result.stdout)
        self.assertNotIn("stale-binary", result.stdout)

    def test_clientweb_gui_remains_available_as_standalone_graphical_mode(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, _ = self.setup_fake_tools(directory)
            result = self.invoke("clientweb_gui", "https://example.com",
                                 launcher=launcher)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout,
                         "launcher <https://example.com>\n")

    def test_clientweb_here_keeps_explicit_text_mode(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, _ = self.setup_fake_tools(directory)
            result = self.invoke("clientweb_here", "https://example.com",
                                 launcher=launcher)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout,
                         "launcher <--text> <https://example.com>\n")

    def test_cli_hash_and_hashfile_are_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            launcher, _, _ = self.setup_fake_tools(directory)
            cli = self.invoke("clientweb", "--version", launcher=launcher)
            hashfile = self.invoke("hashfile", "--algorithm", "sha3-256",
                                   "file with spaces.bin", launcher=launcher)

        self.assertEqual(cli.returncode, 0, cli.stderr)
        self.assertEqual(cli.stdout, "launcher <--version>\n")
        self.assertEqual(hashfile.returncode, 0, hashfile.stderr)
        self.assertEqual(
            hashfile.stdout,
            "launcher <hash> <--algorithm> <sha3-256> <file with spaces.bin>\n")

    def test_url_requires_a_target(self):
        result = self.invoke("url")
        self.assertEqual(result.returncode, 2)
        self.assertIn("Usage: url", result.stderr)


if __name__ == "__main__":
    unittest.main()

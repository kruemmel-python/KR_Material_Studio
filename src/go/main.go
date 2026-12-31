package main

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

const appVersion = "2.0.0"

// Exit codes
const (
	exitOK        = 0
	exitInvalid   = 1
	exitIO        = 2
	exitParse     = 3
	exitNotFound  = 4
	exitAmbiguous = 5
	exitSecurity  = 6
	exitInternal  = 7
)

type GlobalOpts struct {
	JSON        bool
	Verbose     bool
	Quiet       bool
	DryRun      bool
	NoOverwrite bool
	TimeoutSec  int
	Library     string
	Instance    string
}

type Core struct {
	dll              *syscall.LazyDLL
	fnAbiVersion     *syscall.LazyProc
	fnFreeString     *syscall.LazyProc
	fnScanLibrary    *syscall.LazyProc
	fnLoadDB         *syscall.LazyProc
	fnSearch         *syscall.LazyProc
	fnInspect        *syscall.LazyProc
	fnValidate       *syscall.LazyProc
	fnValidateAll    *syscall.LazyProc
	fnDuplicates     *syscall.LazyProc
	fnStats          *syscall.LazyProc
	fnRename         *syscall.LazyProc
	fnCategorize     *syscall.LazyProc
	fnTag            *syscall.LazyProc
	fnFavorite       *syscall.LazyProc
	fnZipInspect     *syscall.LazyProc
	fnZipImport      *syscall.LazyProc
	fnZipExport      *syscall.LazyProc
	fnFbxInspect     *syscall.LazyProc
	fnFbxExtract     *syscall.LazyProc
	fnSyntheticBench *syscall.LazyProc
}

func resolveProjectRoot() string {
	exe, err := os.Executable()
	if err == nil {
		dir := filepath.Dir(exe)
		if strings.EqualFold(filepath.Base(dir), "KR_BUILD") {
			return filepath.Dir(dir)
		}
		if _, err := os.Stat(filepath.Join(dir, "Materials")); err == nil {
			return dir
		}
	}
	cwd, _ := os.Getwd()
	if _, err := os.Stat(filepath.Join(cwd, "Materials")); err == nil {
		return cwd
	}
	return `H:\KR_Flugstudio\KR_Material_Viewer`
}

func loadCore(root string) (*Core, error) {
	dllPath := filepath.Join(root, "KR_BUILD", "kr_mat_core.dll")
	if _, err := os.Stat(dllPath); err != nil {
		return nil, fmt.Errorf("missing core library: %s", dllPath)
	}
	dll := syscall.NewLazyDLL(dllPath)
	if err := dll.Load(); err != nil {
		return nil, err
	}
	return &Core{
		dll:              dll,
		fnAbiVersion:     dll.NewProc("kr_mat_abi_version"),
		fnFreeString:     dll.NewProc("kr_mat_free_string"),
		fnScanLibrary:    dll.NewProc("kr_mat_scan_library"),
		fnLoadDB:         dll.NewProc("kr_mat_load_db"),
		fnSearch:         dll.NewProc("kr_mat_search"),
		fnInspect:        dll.NewProc("kr_mat_inspect"),
		fnValidate:       dll.NewProc("kr_mat_validate"),
		fnValidateAll:    dll.NewProc("kr_mat_validate_all"),
		fnDuplicates:     dll.NewProc("kr_mat_duplicates"),
		fnStats:          dll.NewProc("kr_mat_stats"),
		fnRename:         dll.NewProc("kr_mat_rename"),
		fnCategorize:     dll.NewProc("kr_mat_categorize"),
		fnTag:            dll.NewProc("kr_mat_tag"),
		fnFavorite:       dll.NewProc("kr_mat_favorite"),
		fnZipInspect:     dll.NewProc("kr_mat_zip_inspect"),
		fnZipImport:      dll.NewProc("kr_mat_zip_import"),
		fnZipExport:      dll.NewProc("kr_mat_zip_export"),
		fnFbxInspect:     dll.NewProc("kr_mat_fbx_inspect"),
		fnFbxExtract:     dll.NewProc("kr_mat_fbx_extract"),
		fnSyntheticBench: dll.NewProc("kr_mat_synthetic_bench"),
	}, nil
}

func cstr(s string) *byte {
	b, _ := syscall.BytePtrFromString(s)
	return b
}

func readAndFree(c *Core, p uintptr) string {
	if p == 0 {
		return `{"ok":false,"error":"null output"}`
	}
	var buf []byte
	for i := uintptr(0); i < 64*1024*1024; i++ {
		b := *(*byte)(unsafe.Pointer(p + i)) //nolint:unsafeptr
		if b == 0 {
			break
		}
		buf = append(buf, b)
	}
	c.fnFreeString.Call(p)
	return string(buf)
}

func (c *Core) abiVersion() int {
	r, _, _ := c.fnAbiVersion.Call()
	return int(int32(r))
}

func (c *Core) callOut(proc *syscall.LazyProc, args ...uintptr) (int, string) {
	var outPtr uintptr
	full := append(args, uintptr(unsafe.Pointer(&outPtr)))
	r, _, _ := proc.Call(full...)
	return int(int32(r)), readAndFree(c, outPtr)
}

func dbPath(root string) string {
	return filepath.Join(root, "data", "material_index", "materials_db.json")
}

func blenderExe() string {
	if env := os.Getenv("BLENDER_EXE"); env != "" {
		return env
	}
	return `H:\Blender\blender.exe`
}

func ensureDB(c *Core, root string, opts GlobalOpts) error {
	dp := dbPath(root)
	if _, err := os.Stat(dp); err == nil {
		return nil
	}
	code, _ := c.callOut(c.fnScanLibrary, uintptr(unsafe.Pointer(cstr(opts.Library))), uintptr(unsafe.Pointer(cstr(dp))))
	if code != 0 {
		return errors.New("failed to initialize material database")
	}
	return nil
}

// ---------------- Blender Bridge Discovery & Client ----------------
type BridgeInfo struct {
	InstanceID string `json:"instance_id"`
	PID        int    `json:"pid"`
	Port       int    `json:"port"`
	Token      string `json:"token"`
	Version    string `json:"blender_version"`
	Scene      string `json:"scene"`
}

func loadBridges(root string) []BridgeInfo {
	p := filepath.Join(root, "data", "settings", "blender_bridges.json")
	b, err := os.ReadFile(p)
	if err != nil {
		return nil
	}
	var list []BridgeInfo
	_ = json.Unmarshal(b, &list)
	// Keep only reachable instances
	var alive []BridgeInfo
	for _, bi := range list {
		conn, err := net.DialTimeout("tcp", fmt.Sprintf("127.0.0.1:%d", bi.Port), 250*time.Millisecond)
		if err == nil {
			_ = conn.Close()
			alive = append(alive, bi)
		}
	}
	return alive
}

func pickBridge(root, wanted string) (BridgeInfo, error) {
	alive := loadBridges(root)
	if len(alive) == 0 {
		return BridgeInfo{}, errors.New("no connected KR Material Bridge Blender instance found")
	}
	if wanted != "" {
		for _, bi := range alive {
			if bi.InstanceID == wanted || strconv.Itoa(bi.PID) == wanted || strconv.Itoa(bi.Port) == wanted {
				return bi, nil
			}
		}
		return BridgeInfo{}, fmt.Errorf("requested Blender instance not found: %s", wanted)
	}
	if len(alive) > 1 {
		return BridgeInfo{}, fmt.Errorf("multiple Blender instances running (%d); specify --instance", len(alive))
	}
	return alive[0], nil
}

func sendBridge(bi BridgeInfo, payload map[string]any, timeoutSec int) (string, error) {
	payload["token"] = bi.Token
	b, err := json.Marshal(payload)
	if err != nil {
		return "", err
	}
	b = append(b, '\n')
	conn, err := net.DialTimeout("tcp", fmt.Sprintf("127.0.0.1:%d", bi.Port), time.Duration(timeoutSec)*time.Second)
	if err != nil {
		return "", err
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(time.Duration(timeoutSec) * time.Second))
	if _, err := conn.Write(b); err != nil {
		return "", err
	}
	line, err := bufio.NewReader(conn).ReadString('\n')
	if err != nil && err != io.EOF {
		return "", err
	}
	return strings.TrimSpace(line), nil
}

func runHeadlessBlender(root string, args []string, timeoutSec int) (string, error) {
	ctx, cancel := context.WithTimeout(context.Background(), time.Duration(timeoutSec)*time.Second)
	defer cancel()
	script := filepath.Join(root, "blender", "headless", "kr_headless.py")
	cmdArgs := append([]string{"-b", "--factory-startup", "--python-exit-code", "1", "-P", script, "--"}, args...)
	cmd := exec.CommandContext(ctx, blenderExe(), cmdArgs...)
	var stdout, stderr bytes.Buffer
	cmd.Stdout = &stdout
	cmd.Stderr = &stderr
	err := cmd.Run()
	// Extract last JSON line starting with {"ok":
	out := stdout.String()
	lines := strings.Split(out, "\n")
	for i := len(lines) - 1; i >= 0; i-- {
		t := strings.TrimSpace(lines[i])
		if strings.HasPrefix(t, "{") && strings.HasSuffix(t, "}") {
			return t, err
		}
	}
	if err != nil {
		return "", fmt.Errorf("blender failed: %v | %s", err, strings.TrimSpace(stderr.String()))
	}
	return `{"ok":true}`, nil
}

func printResult(raw string, code int) int {
	fmt.Println(raw)
	return code
}

func errJSON(code int, msg string) string {
	b, _ := json.Marshal(map[string]any{"ok": false, "error_code": code, "error": msg})
	return string(b)
}

func parseFlags(args []string, root string) (GlobalOpts, []string) {
	opts := GlobalOpts{
		TimeoutSec: 120,
		Library:    filepath.Join(root, "Materials"),
	}
	var rest []string
	for i := 0; i < len(args); i++ {
		a := args[i]
		switch a {
		case "--json":
			opts.JSON = true
		case "--verbose":
			opts.Verbose = true
		case "--quiet":
			opts.Quiet = true
		case "--dry-run":
			opts.DryRun = true
		case "--no-overwrite":
			opts.NoOverwrite = true
		case "--timeout":
			if i+1 < len(args) {
				i++
				if v, err := strconv.Atoi(args[i]); err == nil && v > 0 {
					opts.TimeoutSec = v
				}
			}
		case "--library":
			if i+1 < len(args) {
				i++
				opts.Library = args[i]
			}
		case "--instance":
			if i+1 < len(args) {
				i++
				opts.Instance = args[i]
			}
		default:
			rest = append(rest, a)
		}
	}
	return opts, rest
}

func getFlagVal(args []string, name string) (string, bool) {
	for i := 0; i < len(args); i++ {
		if args[i] == name && i+1 < len(args) {
			return args[i+1], true
		}
	}
	return "", false
}

func hasFlag(args []string, name string) bool {
	for _, a := range args {
		if a == name {
			return true
		}
	}
	return false
}

func executeCommand(c *Core, root string, opts GlobalOpts, cmd []string) (int, string) {
	if len(cmd) == 0 || cmd[0] == "help" || cmd[0] == "--help" || cmd[0] == "-h" {
		help := map[string]any{
			"ok":      true,
			"name":    "KR Material Studio CLI",
			"version": appVersion,
			"commands": []string{
				"doctor", "version", "help", "gui", "status",
				"library scan|list|stats|refresh|rebuild-index|rebuild-cache|duplicates|validate|watch",
				"search <query>", "inspect <id>", "validate <id>", "rename <id> <name>",
				"categorize <id> <cat>", "tag <id> --add/--remove <csv>", "favorite <id> --set true|false",
				"preview <id> [--geometry sphere|cube|cylinder|plane|disp] [--output file.png]",
				"compare <id1> <id2> [--output file.png]",
				"import <zip_or_dir>", "export <id> --output file.zip",
				"fbx inspect|extract|import <file.fbx>",
				"blender install-addon|status|instances|scenes|objects|selected|materials|slots|apply|apply-batch|undo|export-asset|export-library",
				"mcp serve",
			},
		}
		b, _ := json.MarshalIndent(help, "", "  ")
		return exitOK, string(b)
	}

	dp := dbPath(root)
	switch cmd[0] {
	case "version", "--version":
		b, _ := json.Marshal(map[string]any{"ok": true, "version": appVersion, "abi_version": c.abiVersion()})
		return exitOK, string(b)

	case "doctor":
		_, blenderErr := os.Stat(blenderExe())
		_, studioErr := os.Stat(filepath.Join(root, "KR_BUILD", "KR_Material_Studio.exe"))
		_, dllErr := os.Stat(filepath.Join(root, "KR_BUILD", "kr_mat_core.dll"))
		_, openclErr := os.Stat(`C:\Windows\System32\OpenCL.dll`)
		_, matErr := os.Stat(opts.Library)
		bridges := loadBridges(root)
		b, _ := json.MarshalIndent(map[string]any{
			"ok":               dllErr == nil && matErr == nil,
			"version":          appVersion,
			"abi_version":      c.abiVersion(),
			"project_root":     root,
			"materials_dir":    opts.Library,
			"materials_ok":     matErr == nil,
			"rust_core_ok":     dllErr == nil,
			"gui_exe_ok":       studioErr == nil,
			"blender_exe":      blenderExe(),
			"blender_ok":       blenderErr == nil,
			"opencl_dll":       openclErr == nil,
			"active_bridges":   len(bridges),
		}, "", "  ")
		return exitOK, string(b)

	case "status":
		_ = ensureDB(c, root, opts)
		code, stats := c.callOut(c.fnStats, uintptr(unsafe.Pointer(cstr(dp))))
		return code, stats

	case "gui":
		guiPath := filepath.Join(root, "KR_BUILD", "KR_Material_Studio.exe")
		p := exec.Command(guiPath)
		if err := p.Start(); err != nil {
			return exitIO, errJSON(exitIO, err.Error())
		}
		return exitOK, fmt.Sprintf(`{"ok":true,"pid":%d}`, p.Process.Pid)

	case "library":
		sub := "stats"
		if len(cmd) > 1 {
			sub = cmd[1]
		}
		switch sub {
		case "scan", "refresh", "rebuild-index":
			mdir := opts.Library
			if len(cmd) > 2 && !strings.HasPrefix(cmd[2], "--") {
				mdir = cmd[2]
			}
			code, out := c.callOut(c.fnScanLibrary, uintptr(unsafe.Pointer(cstr(mdir))), uintptr(unsafe.Pointer(cstr(dp))))
			return code, out
		case "rebuild-cache":
			cdir := filepath.Join(root, "cache", "thumbnails")
			_ = os.RemoveAll(cdir)
			_ = os.MkdirAll(cdir, 0755)
			return exitOK, fmt.Sprintf(`{"ok":true,"cache_cleared":%q}`, cdir)
		case "list":
			_ = ensureDB(c, root, opts)
			code, out := c.callOut(c.fnSearch, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(""))), uintptr(unsafe.Pointer(cstr("{}"))))
			return code, out
		case "stats":
			_ = ensureDB(c, root, opts)
			code, out := c.callOut(c.fnStats, uintptr(unsafe.Pointer(cstr(dp))))
			return code, out
		case "duplicates":
			_ = ensureDB(c, root, opts)
			code, out := c.callOut(c.fnDuplicates, uintptr(unsafe.Pointer(cstr(dp))))
			return code, out
		case "validate":
			_ = ensureDB(c, root, opts)
			code, out := c.callOut(c.fnValidateAll, uintptr(unsafe.Pointer(cstr(dp))))
			return code, out
		case "watch":
			_ = ensureDB(c, root, opts)
			fmt.Fprintln(os.Stderr, "[WATCH] monitoring", opts.Library)
			for i := 0; i < 1; i++ {
				time.Sleep(200 * time.Millisecond)
				c.callOut(c.fnScanLibrary, uintptr(unsafe.Pointer(cstr(opts.Library))), uintptr(unsafe.Pointer(cstr(dp))))
			}
			return exitOK, `{"ok":true,"watched":true}`
		default:
			return exitInvalid, errJSON(exitInvalid, "unknown library subcommand: "+sub)
		}

	case "search":
		_ = ensureDB(c, root, opts)
		q := ""
		if len(cmd) > 1 && !strings.HasPrefix(cmd[1], "--") {
			q = cmd[1]
		}
		flt := map[string]any{}
		if v, ok := getFlagVal(cmd, "--category"); ok {
			flt["category"] = v
		}
		if v, ok := getFlagVal(cmd, "--channel"); ok {
			flt["channel"] = v
		}
		if v, ok := getFlagVal(cmd, "--resolution"); ok {
			if n, err := strconv.Atoi(v); err == nil {
				flt["resolution"] = n
			}
		}
		if hasFlag(cmd, "--alpha") {
			flt["alpha"] = true
		}
		if hasFlag(cmd, "--favorite") {
			flt["favorite"] = true
		}
		fb, _ := json.Marshal(flt)
		code, out := c.callOut(c.fnSearch, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(q))), uintptr(unsafe.Pointer(cstr(string(fb)))))
		return code, out

	case "inspect":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: inspect <id>")
		}
		_ = ensureDB(c, root, opts)
		code, out := c.callOut(c.fnInspect, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))))
		return code, out

	case "validate":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: validate <id>")
		}
		_ = ensureDB(c, root, opts)
		code, out := c.callOut(c.fnValidate, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))))
		return code, out

	case "rename":
		if len(cmd) < 3 {
			return exitInvalid, errJSON(exitInvalid, "usage: rename <id> <display_name>")
		}
		_ = ensureDB(c, root, opts)
		code, out := c.callOut(c.fnRename, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))), uintptr(unsafe.Pointer(cstr(cmd[2]))))
		return code, out

	case "categorize":
		if len(cmd) < 3 {
			return exitInvalid, errJSON(exitInvalid, "usage: categorize <id> <category>")
		}
		_ = ensureDB(c, root, opts)
		code, out := c.callOut(c.fnCategorize, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))), uintptr(unsafe.Pointer(cstr(cmd[2]))))
		return code, out

	case "tag":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: tag <id> --add/--remove <csv>")
		}
		_ = ensureDB(c, root, opts)
		add, _ := getFlagVal(cmd, "--add")
		rem, _ := getFlagVal(cmd, "--remove")
		code, out := c.callOut(c.fnTag, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))), uintptr(unsafe.Pointer(cstr(add))), uintptr(unsafe.Pointer(cstr(rem))))
		return code, out

	case "favorite":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: favorite <id> --set true|false")
		}
		_ = ensureDB(c, root, opts)
		valStr, _ := getFlagVal(cmd, "--set")
		val := uintptr(0)
		if strings.EqualFold(valStr, "true") || valStr == "1" {
			val = 1
		}
		code, out := c.callOut(c.fnFavorite, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))), val)
		return code, out

	case "preview":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: preview <id> [--geometry sphere|cube|cylinder|plane|disp] [--output file.png]")
		}
		_ = ensureDB(c, root, opts)
		geom, ok := getFlagVal(cmd, "--geometry")
		if !ok {
			geom = "sphere"
		}
		outPng, ok := getFlagVal(cmd, "--output")
		if !ok {
			outPng = filepath.Join(root, "cache", "thumbnails", cmd[1]+"_"+geom+".png")
		}
		_ = os.MkdirAll(filepath.Dir(outPng), 0755)
		guiExe := filepath.Join(root, "KR_BUILD", "KR_Material_Studio.exe")
		pArgs := []string{"--preview", cmd[1], "--geometry", geom, "--output", outPng}
		if hasFlag(cmd, "--alpha") {
			pArgs = append(pArgs, "--alpha")
		}
		p := exec.Command(guiExe, pArgs...)
		if err := p.Run(); err != nil {
			return exitInternal, errJSON(exitInternal, "preview render failed: "+err.Error())
		}
		b, _ := json.Marshal(map[string]any{"ok": true, "material": cmd[1], "geometry": geom, "output": outPng})
		return exitOK, string(b)

	case "compare":
		if len(cmd) < 3 {
			return exitInvalid, errJSON(exitInvalid, "usage: compare <id1> <id2> [--output file.png]")
		}
		_ = ensureDB(c, root, opts)
		outPng, ok := getFlagVal(cmd, "--output")
		if !ok {
			outPng = filepath.Join(root, "test_output", "compare_"+cmd[1]+"_"+cmd[2]+".png")
		}
		_ = os.MkdirAll(filepath.Dir(outPng), 0755)
		guiExe := filepath.Join(root, "KR_BUILD", "KR_Material_Studio.exe")
		p := exec.Command(guiExe, "--compare", cmd[1], cmd[2], "--output", outPng)
		if err := p.Run(); err != nil {
			return exitInternal, errJSON(exitInternal, "compare render failed: "+err.Error())
		}
		b, _ := json.Marshal(map[string]any{"ok": true, "left": cmd[1], "right": cmd[2], "output": outPng})
		return exitOK, string(b)

	case "import":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: import <zip_or_dir>")
		}
		src := cmd[1]
		now := uintptr(0)
		if opts.NoOverwrite {
			now = 1
		}
		if strings.HasSuffix(strings.ToLower(src), ".zip") {
			code, out := c.callOut(c.fnZipImport, uintptr(unsafe.Pointer(cstr(src))), uintptr(unsafe.Pointer(cstr(opts.Library))), uintptr(unsafe.Pointer(cstr(dp))), now)
			return code, out
		}
		code, out := c.callOut(c.fnScanLibrary, uintptr(unsafe.Pointer(cstr(src))), uintptr(unsafe.Pointer(cstr(dp))))
		return code, out

	case "export":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: export <id> --output file.zip")
		}
		outZip, ok := getFlagVal(cmd, "--output")
		if !ok {
			outZip = filepath.Join(root, "test_output", cmd[1]+".zip")
		}
		now := uintptr(0)
		if opts.NoOverwrite {
			now = 1
		}
		code, out := c.callOut(c.fnZipExport, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(cmd[1]))), uintptr(unsafe.Pointer(cstr(outZip))), now)
		return code, out

	case "fbx":
		if len(cmd) < 3 {
			return exitInvalid, errJSON(exitInvalid, "usage: fbx inspect|extract|import <file.fbx>")
		}
		sub, fbxPath := cmd[1], cmd[2]
		switch sub {
		case "inspect":
			code, out := c.callOut(c.fnFbxInspect, uintptr(unsafe.Pointer(cstr(fbxPath))))
			return code, out
		case "extract", "import":
			backend, _ := getFlagVal(cmd, "--backend")
			if backend == "" {
				backend = "native"
			}
			outDir, ok := getFlagVal(cmd, "--output")
			if !ok {
				base := strings.TrimSuffix(filepath.Base(fbxPath), filepath.Ext(fbxPath))
				if sub == "import" {
					outDir = filepath.Join(opts.Library, "fbx_"+base)
				} else {
					outDir = filepath.Join(root, "test_output", base+"_textures")
				}
			}
			if backend == "blender" {
				script := filepath.Join(root, "extract_fbx_textures.py")
				ctx, cancel := context.WithTimeout(context.Background(), time.Duration(opts.TimeoutSec)*time.Second)
				defer cancel()
				cproc := exec.CommandContext(ctx, blenderExe(), "-b", "--factory-startup", "--python-exit-code", "1", "-P", script, "--", fbxPath, outDir)
				outB, err := cproc.CombinedOutput()
				if err != nil {
					return exitInternal, errJSON(exitInternal, "blender fbx extract failed: "+err.Error()+" | "+string(outB))
				}
				mBytes, _ := os.ReadFile(filepath.Join(outDir, "manifest.json"))
				if len(mBytes) > 0 {
					return exitOK, string(mBytes)
				}
				return exitOK, fmt.Sprintf(`{"ok":true,"backend":"blender","output":%q}`, outDir)
			}
			emb := uintptr(0)
			if hasFlag(cmd, "--embedded-only") {
				emb = 1
			}
			code, out := c.callOut(c.fnFbxExtract, uintptr(unsafe.Pointer(cstr(fbxPath))), uintptr(unsafe.Pointer(cstr(outDir))), emb)
			if code == 0 && sub == "import" {
				c.callOut(c.fnScanLibrary, uintptr(unsafe.Pointer(cstr(opts.Library))), uintptr(unsafe.Pointer(cstr(dp))))
			}
			return code, out
		default:
			return exitInvalid, errJSON(exitInvalid, "unknown fbx subcommand: "+sub)
		}

	case "blender":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: blender <subcommand>")
		}
		sub := cmd[1]
		switch sub {
		case "install-addon":
			res, err := runHeadlessBlender(root, []string{"install-addon", filepath.Join(root, "blender", "kr_material_bridge")}, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		case "instances":
			bridges := loadBridges(root)
			b, _ := json.Marshal(map[string]any{"ok": true, "count": len(bridges), "instances": bridges})
			return exitOK, string(b)
		case "status", "scenes", "objects", "selected", "materials":
			bi, err := pickBridge(root, opts.Instance)
			if err != nil {
				return exitNotFound, errJSON(exitNotFound, err.Error())
			}
			resp, err := sendBridge(bi, map[string]any{"cmd": sub}, opts.TimeoutSec)
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			return exitOK, resp
		case "slots":
			obj, _ := getFlagVal(cmd, "--object")
			bi, err := pickBridge(root, opts.Instance)
			if err != nil {
				return exitNotFound, errJSON(exitNotFound, err.Error())
			}
			resp, err := sendBridge(bi, map[string]any{"cmd": "slots", "object": obj}, opts.TimeoutSec)
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			return exitOK, resp
		case "undo":
			bi, err := pickBridge(root, opts.Instance)
			if err != nil {
				return exitNotFound, errJSON(exitNotFound, err.Error())
			}
			resp, err := sendBridge(bi, map[string]any{"cmd": "undo"}, opts.TimeoutSec)
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			return exitOK, resp
		case "apply":
			if len(cmd) < 3 {
				return exitInvalid, errJSON(exitInvalid, "usage: blender apply <mat> [options]")
			}
			_ = ensureDB(c, root, opts)
			matID := cmd[2]
			code, matJSON := c.callOut(c.fnInspect, uintptr(unsafe.Pointer(cstr(dp))), uintptr(unsafe.Pointer(cstr(matID))))
			if code != 0 {
				return code, matJSON
			}
			slotStr, _ := getFlagVal(cmd, "--slot")
			slotIdx := 0
			if slotStr != "" {
				slotIdx, _ = strconv.Atoi(slotStr)
			}
			if blendIn, ok := getFlagVal(cmd, "--blend"); ok {
				objName, _ := getFlagVal(cmd, "--object")
				outBlend, _ := getFlagVal(cmd, "--output")
				if outBlend == "" {
					outBlend = strings.TrimSuffix(blendIn, filepath.Ext(blendIn)) + "_textured.blend"
				}
				if opts.NoOverwrite {
					if _, err := os.Stat(outBlend); err == nil {
						return exitInvalid, errJSON(exitInvalid, "output blend exists")
					}
				}
				res, err := runHeadlessBlender(root, []string{"apply", "--db", dp, "--root", root, "--blend", blendIn, "--output", outBlend, "--material", matID, "--object", objName, "--slot", strconv.Itoa(slotIdx)}, opts.TimeoutSec)
				if err != nil {
					return exitInternal, errJSON(exitInternal, err.Error())
				}
				return exitOK, res
			}
			bi, err := pickBridge(root, opts.Instance)
			if err != nil {
				return exitNotFound, errJSON(exitNotFound, err.Error())
			}
			var matObj map[string]any
			_ = json.Unmarshal([]byte(matJSON), &matObj)
			req := map[string]any{"cmd": "apply", "material": matObj, "materials_root": root, "slot": slotIdx, "dry_run": opts.DryRun}
			if hasFlag(cmd, "--selected") {
				req["selected"] = true
			}
			if o, ok := getFlagVal(cmd, "--object"); ok {
				req["objects"] = []string{o}
			}
			if osStr, ok := getFlagVal(cmd, "--objects"); ok {
				req["objects"] = strings.Split(osStr, ",")
			}
			resp, err := sendBridge(bi, req, opts.TimeoutSec)
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			return exitOK, resp
		case "assign-region":
			_ = ensureDB(c, root, opts)
			hArgs := []string{"assign-region", "--db", dp, "--root", root}
			for _, fl := range []string{
				"--blend", "--input", "--output", "--object", "--material", "--tex-dir",
				"--slot", "--slot-name", "--source-slot", "--source-slot-name",
				"--min-z", "--max-z", "--min-z-rel", "--max-z-rel",
				"--normal-up-min", "--normal-up-max", "--normal-abs-z-max",
				"--rules", "--export-obj", "--export-glb", "--export-fbx", "--render",
			} {
				if v, ok := getFlagVal(cmd, fl); ok {
					hArgs = append(hArgs, fl, v)
				}
			}
			if hasFlag(cmd, "--world") {
				hArgs = append(hArgs, "--world")
			}
			res, err := runHeadlessBlender(root, hArgs, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		case "apply-batch":
			if len(cmd) < 3 {
				return exitInvalid, errJSON(exitInvalid, "usage: blender apply-batch <assignments.json>")
			}
			_ = ensureDB(c, root, opts)
			bi, err := pickBridge(root, opts.Instance)
			if err != nil {
				// Fallback headless if --blend supplied
				if blendIn, ok := getFlagVal(cmd, "--blend"); ok {
					outBlend, _ := getFlagVal(cmd, "--output")
					res, err2 := runHeadlessBlender(root, []string{"apply-batch", "--db", dp, "--root", root, "--blend", blendIn, "--output", outBlend, "--batch", cmd[2]}, opts.TimeoutSec)
					if err2 != nil {
						return exitInternal, errJSON(exitInternal, err2.Error())
					}
					return exitOK, res
				}
				return exitNotFound, errJSON(exitNotFound, err.Error())
			}
			bData, err := os.ReadFile(cmd[2])
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			var batch map[string]any
			if err := json.Unmarshal(bData, &batch); err != nil {
				return exitParse, errJSON(exitParse, err.Error())
			}
			resp, err := sendBridge(bi, map[string]any{"cmd": "apply_batch", "db": dp, "materials_root": root, "assignments": batch["assignments"], "dry_run": opts.DryRun}, opts.TimeoutSec)
			if err != nil {
				return exitIO, errJSON(exitIO, err.Error())
			}
			return exitOK, resp
		case "export-asset":
			if len(cmd) < 3 {
				return exitInvalid, errJSON(exitInvalid, "usage: blender export-asset <mat> --output <dir>")
			}
			_ = ensureDB(c, root, opts)
			outDir, ok := getFlagVal(cmd, "--output")
			if !ok {
				outDir = filepath.Join(root, "test_output", "assets")
			}
			res, err := runHeadlessBlender(root, []string{"export-asset", "--db", dp, "--root", root, "--material", cmd[2], "--output", outDir}, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		case "export-mesh":
			if len(cmd) < 3 {
				return exitInvalid, errJSON(exitInvalid, "usage: blender export-mesh <mat> --format fbx|glb|obj|all --output <dir_or_file>")
			}
			_ = ensureDB(c, root, opts)
			fmtName, ok := getFlagVal(cmd, "--format")
			if !ok {
				fmtName = "all"
			}
			outPath, ok := getFlagVal(cmd, "--output")
			if !ok {
				outPath = filepath.Join(root, "test_output", "mesh_exports")
			}
			res, err := runHeadlessBlender(root, []string{"export-mesh", "--db", dp, "--root", root, "--material", cmd[2], "--format", fmtName, "--output", outPath}, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		case "export-custom-mesh":
			_ = ensureDB(c, root, opts)
			matID, ok := getFlagVal(cmd, "--material")
			if !ok {
				return exitInvalid, errJSON(exitInvalid, "usage: blender export-custom-mesh --material <id> [--obj <path>] [--tex-dir <dir>] --format fbx|glb|obj|all --output <path>")
			}
			fmtName, ok := getFlagVal(cmd, "--format")
			if !ok {
				fmtName = "glb"
			}
			outPath, ok := getFlagVal(cmd, "--output")
			if !ok {
				outPath = filepath.Join(root, "test_output", "editor_exports")
			}
			hArgs := []string{"export-custom-mesh", "--db", dp, "--root", root, "--material", matID, "--format", fmtName, "--output", outPath}
			if objP, ok := getFlagVal(cmd, "--obj"); ok && objP != "" {
				hArgs = append(hArgs, "--obj", objP)
			}
			if td, ok := getFlagVal(cmd, "--tex-dir"); ok && td != "" {
				hArgs = append(hArgs, "--tex-dir", td)
			}
			res, err := runHeadlessBlender(root, hArgs, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		case "export-library":
			_ = ensureDB(c, root, opts)
			outBlend, ok := getFlagVal(cmd, "--output")
			if !ok {
				outBlend = filepath.Join(root, "test_output", "KR_Materials.blend")
			}
			hArgs := []string{"export-library", "--db", dp, "--root", root, "--output", outBlend}
			if hasFlag(cmd, "--pack-textures") {
				hArgs = append(hArgs, "--pack-textures")
			}
			res, err := runHeadlessBlender(root, hArgs, opts.TimeoutSec)
			if err != nil {
				return exitInternal, errJSON(exitInternal, err.Error())
			}
			return exitOK, res
		default:
			return exitInvalid, errJSON(exitInvalid, "unknown blender subcommand: "+sub)
		}

	case "texture":
		if len(cmd) < 3 || cmd[1] != "sync" {
			return exitInvalid, errJSON(exitInvalid, "usage: texture sync <mat> [--basecolor <file>] [--brightness N] [--contrast N] [--saturation N] [--hue N] [--roughness-offset F] [--normal-strength F] --output <dir>")
		}
		_ = ensureDB(c, root, opts)
		outDir, ok := getFlagVal(cmd, "--output")
		if !ok {
			outDir = filepath.Join(root, "test_output", "edited_materials", cmd[2]+"_edited")
		}
		hArgs := []string{"sync-textures", "--db", dp, "--root", root, "--material", cmd[2], "--output", outDir}
		for _, fl := range []string{"--basecolor", "--brightness", "--contrast", "--saturation", "--hue", "--roughness-offset", "--normal-strength"} {
			if v, ok := getFlagVal(cmd, fl); ok && v != "" {
				hArgs = append(hArgs, fl, v)
			}
		}
		res, err := runHeadlessBlender(root, hArgs, opts.TimeoutSec)
		if err != nil {
			return exitInternal, errJSON(exitInternal, err.Error())
		}
		return exitOK, res

	case "engine":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: engine list | generate-viking | generate-garment")
		}
		switch cmd[1] {
		case "list":
			src, _ := getFlagVal(cmd, "--source")
			if src == "" {
				src = "all"
			}
			q, _ := getFlagVal(cmd, "--search")
			q = strings.ToLower(q)
			out := map[string]any{"ok": true, "source": src}
			if src == "all" || src == "garment" {
				var gList []map[string]string
				if raw, err := os.ReadFile(`H:\KR-Garment-Studio\addon\cuts.tsv`); err == nil {
					for _, ln := range strings.Split(string(raw), "\n") {
						ln = strings.TrimSpace(ln)
						if ln == "" || strings.HasPrefix(ln, "#") {
							continue
						}
						cols := strings.Split(ln, "|")
						if len(cols) >= 5 {
							if q == "" || strings.Contains(strings.ToLower(cols[0]+" "+cols[1]+" "+cols[2]), q) {
								gList = append(gList, map[string]string{"id": cols[0], "category": cols[1], "name": cols[2], "material": cols[4]})
							}
						}
					}
				}
				out["garment_count"] = len(gList)
				out["garment_items"] = gList
			}
			if src == "all" || src == "viking" {
				var vList []map[string]string
				if raw, err := os.ReadFile(`H:\KR-Garment-Studio-objekts\addon\viking_catalog.json`); err == nil {
					var cat struct {
						Items map[string]struct {
							Category        string `json:"category"`
							Label           string `json:"label"`
							DefaultMaterial string `json:"default_material"`
						} `json:"items"`
					}
					if json.Unmarshal(raw, &cat) == nil {
						for k, v := range cat.Items {
							lbl := v.Label
							if lbl == "" {
								lbl = k
							}
							if q == "" || strings.Contains(strings.ToLower(k+" "+v.Category+" "+lbl), q) {
								vList = append(vList, map[string]string{"id": k, "category": v.Category, "name": lbl, "material": v.DefaultMaterial})
							}
						}
					}
				}
				out["viking_count"] = len(vList)
				out["viking_items"] = vList
			}
			if src == "all" || src == "garment" || src == "factory" {
				var gAstrid, gEirik []map[string]string
				for _, fig := range []string{"Astrid", "Eirik"} {
					fRoot := filepath.Join(`H:\KR-Garment-Studio\exports\Factory-2.0`, fig)
					entries, err := os.ReadDir(fRoot)
					if err != nil {
						continue
					}
					for _, de := range entries {
						if !de.IsDir() {
							continue
						}
						obj := filepath.Join(fRoot, de.Name(), "garment.obj")
						if _, err := os.Stat(obj); err != nil {
							continue
						}
						nm := de.Name()
						if dash := strings.Index(nm, "-"); dash >= 0 && dash+1 < len(nm) {
							nm = nm[dash+1:]
						}
						if q == "" || strings.Contains(strings.ToLower(fig+" "+nm), q) {
							rec := map[string]string{"id": nm, "figure": fig, "path": obj}
							if fig == "Astrid" {
								gAstrid = append(gAstrid, rec)
							} else {
								gEirik = append(gEirik, rec)
							}
						}
					}
				}
				out["factory_astrid_count"] = len(gAstrid)
				out["factory_eirik_count"] = len(gEirik)
				out["factory_eirik_items"] = gEirik
			}
			if src == "all" || src == "outfits" {
				var oList []map[string]string
				oRoot := `H:\KR-Garment-Studio\exports\Outfits-2.0`
				_ = filepath.WalkDir(oRoot, func(path string, d os.DirEntry, err error) error {
					if err != nil || d.IsDir() {
						return nil
					}
					ext := strings.ToLower(filepath.Ext(d.Name()))
					if ext == ".glb" || ext == ".obj" {
						rel, _ := filepath.Rel(oRoot, path)
						cat := filepath.ToSlash(filepath.Dir(rel))
						nm := strings.TrimSuffix(d.Name(), filepath.Ext(d.Name()))
						if q == "" || strings.Contains(strings.ToLower(cat+" "+nm), q) {
							oList = append(oList, map[string]string{"id": nm, "category": cat, "path": path})
						}
					}
					return nil
				})
				out["outfits_count"] = len(oList)
				out["outfits_items"] = oList
			}
			if src == "all" || src == "scenes" {
				var sList []map[string]string
				sRoot := `H:\KR-Garment-Studio-objekts\exports\scenes`
				_ = filepath.WalkDir(sRoot, func(path string, d os.DirEntry, err error) error {
					if err != nil || d.IsDir() {
						return nil
					}
					ext := strings.ToLower(filepath.Ext(d.Name()))
					if ext == ".glb" || ext == ".obj" {
						rel, _ := filepath.Rel(sRoot, path)
						cat := filepath.ToSlash(filepath.Dir(rel))
						nm := strings.TrimSuffix(d.Name(), filepath.Ext(d.Name()))
						if q == "" || strings.Contains(strings.ToLower(cat+" "+nm), q) {
							sList = append(sList, map[string]string{"id": nm, "category": cat, "path": path})
						}
					}
					return nil
				})
				out["scenes_count"] = len(sList)
				out["scenes_items"] = sList
			}
			b, _ := json.Marshal(out)
			return exitOK, string(b)

		case "generate-viking":
			item, ok := getFlagVal(cmd, "--item")
			if !ok {
				return exitInvalid, errJSON(exitInvalid, "usage: engine generate-viking --item <id> [--material <m>] [--secondary-material <m2>] [--length L] [--width W] [--height H] [--detail 1|2|3] [--ornament F] [--wear F] [--seed N] [--texture-resolution R] [--output <dir>]")
			}
			mat, _ := getFlagVal(cmd, "--material")
			if mat == "" {
				mat = "aged_oak"
			}
			detail, _ := getFlagVal(cmd, "--detail")
			if detail == "" {
				detail = "2"
			}
			seed, _ := getFlagVal(cmd, "--seed")
			if seed == "" {
				seed = "42"
			}
			outDir, _ := getFlagVal(cmd, "--output")
			if outDir == "" {
				outDir = filepath.Join(root, "test_output", "engine_meshes", "viking_"+item)
			}
			_ = os.MkdirAll(outDir, 0o755)
			vArgs := []string{"/c", `H:\KR-Garment-Studio-objekts\KR_VIKING.cmd`,
				"create", "--item", item, "--material", mat, "--detail", detail, "--seed", seed,
				"--formats", "obj", "glb", "fbx", "--out", outDir}
			copyMats := []string{mat}
			if sec, ok2 := getFlagVal(cmd, "--secondary-material"); ok2 && sec != "" {
				vArgs = append(vArgs, "--secondary-material", sec)
				copyMats = append(copyMats, sec)
			}
			for _, fl := range []string{"--length", "--width", "--height", "--ornament", "--wear", "--texture-resolution"} {
				if v, ok2 := getFlagVal(cmd, fl); ok2 && v != "" {
					vArgs = append(vArgs, fl, v)
				}
			}
			ctx, cancel := context.WithTimeout(context.Background(), time.Duration(opts.TimeoutSec)*time.Second)
			defer cancel()
			ec := exec.CommandContext(ctx, "cmd", vArgs...)
			raw, err := ec.CombinedOutput()
			if err != nil {
				return exitInternal, errJSON(exitInternal, strings.TrimSpace(string(raw))+": "+err.Error())
			}
			// Copy real PBR textures from Viking Material/<mat> right beside the generated .obj!
			for _, cm := range copyMats {
				vMatDir := filepath.Join(`H:\KR-Garment-Studio-objekts\Material`, cm)
				if ents, e2 := os.ReadDir(vMatDir); e2 == nil {
					for _, e := range ents {
						if e.IsDir() {
							continue
						}
						lo := strings.ToLower(e.Name())
						if strings.HasSuffix(lo, ".png") || strings.HasSuffix(lo, ".jpg") {
							if b, er := os.ReadFile(filepath.Join(vMatDir, e.Name())); er == nil {
								_ = os.WriteFile(filepath.Join(outDir, e.Name()), b, 0o644)
							}
						}
					}
				}
			}
			return exitOK, string(raw)

		case "generate-garment":
			item, ok := getFlagVal(cmd, "--item")
			if !ok {
				return exitInvalid, errJSON(exitInvalid, "usage: engine generate-garment --item <id> [--fit regular] [--lod 0] [--output <dir>]")
			}
			fit, _ := getFlagVal(cmd, "--fit")
			if fit == "" {
				fit = "regular"
			}
			lod, _ := getFlagVal(cmd, "--lod")
			if lod == "" {
				lod = "0"
			}
			outDir, _ := getFlagVal(cmd, "--output")
			if outDir == "" {
				outDir = filepath.Join(root, "test_output", "engine_meshes", "garment_"+item)
			}
			_ = os.MkdirAll(outDir, 0o755)
			ctx, cancel := context.WithTimeout(context.Background(), time.Duration(opts.TimeoutSec)*time.Second)
			defer cancel()
			ec := exec.CommandContext(ctx, "cmd", "/c", `H:\KR-Garment-Studio\KR_GARMENT.cmd`,
				"create", "--factory", "--item", item, "--fit", fit, "--lod", lod,
				"--no-preview", "--formats", "obj", "glb", "fbx", "--out", outDir)
			raw, err := ec.CombinedOutput()
			if err != nil {
				return exitInternal, errJSON(exitInternal, strings.TrimSpace(string(raw))+": "+err.Error())
			}
			// Copy real 2K fabric textures referenced in report.json right beside garment.obj!
			if rb, er := os.ReadFile(filepath.Join(outDir, "report.json")); er == nil {
				var rep struct {
					Materials map[string]string `json:"materials"`
				}
				if json.Unmarshal(rb, &rep) == nil {
					for _, rel := range rep.Materials {
						fDir := filepath.Join(`H:\KR-Garment-Studio`, filepath.FromSlash(rel))
						if ents, e2 := os.ReadDir(fDir); e2 == nil {
							for _, e := range ents {
								if e.IsDir() {
									continue
								}
								lo := strings.ToLower(e.Name())
								if strings.HasSuffix(lo, ".png") || strings.HasSuffix(lo, ".jpg") {
									if b, er2 := os.ReadFile(filepath.Join(fDir, e.Name())); er2 == nil {
										_ = os.WriteFile(filepath.Join(outDir, e.Name()), b, 0o644)
									}
								}
							}
						}
						break
					}
				}
			}
			return exitOK, string(raw)
		default:
			return exitInvalid, errJSON(exitInvalid, "unknown engine subcommand: "+cmd[1])
		}

	case "fit":
		if len(cmd) < 2 {
			return exitInvalid, errJSON(exitInvalid, "usage: fit surface-fit | contact-fit | physics-fit | rig-transfer ...")
		}
		fitScript := filepath.Join(root, "blender", "kr_fit_engine.py")
		sub := cmd[1]
		hArgs := []string{sub}
		for _, fl := range []string{"--target", "--source", "--rig-source", "--output", "--mode", "--region",
			"--clearance-mm", "--offset-mm", "--thickness-mm", "--bevel-mm", "--smooth", "--z-min", "--z-max",
			"--frames", "--mass", "--tension", "--bending", "--collision-mm", "--max-influences"} {
			if v, ok := getFlagVal(cmd, fl); ok && v != "" {
				hArgs = append(hArgs, fl, v)
			}
		}
		if _, hasOut := getFlagVal(cmd, "--output"); !hasOut {
			hArgs = append(hArgs, "--output", filepath.Join(root, "test_output", "fit_engine", sub))
		}
		ctx, cancel := context.WithTimeout(context.Background(), time.Duration(opts.TimeoutSec)*time.Second)
		defer cancel()
		full := append([]string{"--background", "--factory-startup", "--python-exit-code", "1", "--python", fitScript, "--"}, hArgs...)
		ec := exec.CommandContext(ctx, blenderExe(), full...)
		raw, err := ec.CombinedOutput()
		lines := strings.Split(strings.TrimSpace(string(raw)), "\n")
		for i := len(lines) - 1; i >= 0; i-- {
			ln := strings.TrimSpace(lines[i])
			if strings.HasPrefix(ln, "{") && strings.HasSuffix(ln, "}") {
				if err != nil {
					return exitInternal, ln
				}
				return exitOK, ln
			}
		}
		if err != nil {
			return exitInternal, errJSON(exitInternal, strings.TrimSpace(string(raw))+": "+err.Error())
		}
		return exitOK, strings.TrimSpace(string(raw))

	case "mcp":
		if len(cmd) > 1 && cmd[1] == "serve" {
			return runMCPServer(c, root, opts), ""
		}
		return exitInvalid, errJSON(exitInvalid, "usage: mcp serve")

	case "bench":
		n := 95
		if len(cmd) > 1 {
			if v, err := strconv.Atoi(cmd[1]); err == nil {
				n = v
			}
		}
		outDB := filepath.Join(root, "test_output", fmt.Sprintf("bench_%d.json", n))
		code, out := c.callOut(c.fnSyntheticBench, uintptr(n), uintptr(unsafe.Pointer(cstr(outDB))))
		return code, out
	}
	return exitInvalid, errJSON(exitInvalid, "unknown command: "+cmd[0])
}

// ---------------- Local MCP Server (JSON-RPC 2.0 over stdio) ----------------
type MCPReq struct {
	JSONRPC string          `json:"jsonrpc"`
	ID      any             `json:"id"`
	Method  string          `json:"method"`
	Params  json.RawMessage `json:"params"`
}

func mcpToolDefs() []map[string]any {
	mk := func(name, desc string, props map[string]any, req []string) map[string]any {
		return map[string]any{
			"name":        name,
			"description": desc,
			"inputSchema": map[string]any{"type": "object", "properties": props, "required": req},
		}
	}
	str := func(d string) map[string]any { return map[string]any{"type": "string", "description": d} }
	num := func(d string) map[string]any { return map[string]any{"type": "integer", "description": d} }
	boo := func(d string) map[string]any { return map[string]any{"type": "boolean", "description": d} }
	return []map[string]any{
		mk("kr_material_doctor", "Check KR Material Studio environment, toolchains, GPU, and Blender status.", map[string]any{}, nil),
		mk("kr_material_search", "Semantically search local PBR materials (German/English synonyms, filters).", map[string]any{"query": str("Search query"), "category": str("Category filter"), "channel": str("Required channel"), "resolution": num("Min resolution"), "alpha": boo("Require alpha")}, nil),
		mk("kr_material_list", "List all indexed materials in the local library.", map[string]any{}, nil),
		mk("kr_material_inspect", "Inspect metadata and all texture channels of a material.", map[string]any{"material": str("Material ID or name")}, []string{"material"}),
		mk("kr_material_validate", "Validate a material for missing channels or resolution mismatches.", map[string]any{"material": str("Material ID or name")}, []string{"material"}),
		mk("kr_material_preview", "Render a PBR preview PNG of a material.", map[string]any{"material": str("Material ID"), "geometry": str("sphere|cube|cylinder|plane|disp"), "output": str("Output PNG path")}, []string{"material"}),
		mk("kr_material_compare", "Render a side-by-side comparison PNG of two materials.", map[string]any{"left": str("First material ID"), "right": str("Second material ID"), "output": str("Output PNG path")}, []string{"left", "right"}),
		mk("kr_material_import", "Import a material ZIP/folder into the local library.", map[string]any{"path": str("ZIP or directory path")}, []string{"path"}),
		mk("kr_material_export", "Export a material package as a ZIP archive.", map[string]any{"material": str("Material ID"), "output": str("Output ZIP path")}, []string{"material", "output"}),
		mk("kr_material_rename", "Update the friendly display name in the DB (never renames folder).", map[string]any{"material": str("Material ID"), "display_name": str("New display name")}, []string{"material", "display_name"}),
		mk("kr_material_categorize", "Assign a confirmed category to a material.", map[string]any{"material": str("Material ID"), "category": str("Category name")}, []string{"material", "category"}),
		mk("kr_material_tag", "Add or remove tags on a material.", map[string]any{"material": str("Material ID"), "add": str("Comma-separated tags"), "remove": str("Comma-separated tags")}, []string{"material"}),
		mk("kr_material_library_stats", "Return statistics of the indexed material library.", map[string]any{}, nil),
		mk("kr_material_library_refresh", "Rescan Materials folder and update persistent index.", map[string]any{}, nil),
		mk("kr_fbx_inspect", "Inspect embedded and referenced textures in a binary FBX without loading geometry.", map[string]any{"path": str("FBX path")}, []string{"path"}),
		mk("kr_fbx_extract", "Extract textures from an FBX file via native Rust streaming parser or Blender fallback.", map[string]any{"path": str("FBX path"), "output": str("Output dir"), "embedded_only": boo("Only embedded"), "backend": str("native|blender")}, []string{"path"}),
		mk("kr_fbx_import", "Extract FBX textures directly into the material library.", map[string]any{"path": str("FBX path")}, []string{"path"}),
		mk("kr_blender_status", "Query active KR Material Bridge Blender status.", map[string]any{"instance": str("Optional instance id")}, nil),
		mk("kr_blender_instances", "List connected KR Material Bridge Blender instances.", map[string]any{}, nil),
		mk("kr_blender_list_objects", "List mesh objects in the active Blender scene.", map[string]any{"instance": str("Optional instance id")}, nil),
		mk("kr_blender_selected_objects", "List currently selected objects in Blender.", map[string]any{"instance": str("Optional instance id")}, nil),
		mk("kr_blender_material_slots", "List material slots on a Blender object.", map[string]any{"object": str("Object name"), "instance": str("Optional instance id")}, []string{"object"}),
		mk("kr_blender_apply_material", "Apply a PBR material to a Blender mesh (live bridge or headless .blend).", map[string]any{"material": str("Material ID"), "object": str("Object name"), "slot": num("Material slot"), "blend": str("Optional headless .blend input"), "output": str("Optional headless .blend output"), "instance": str("Optional instance id")}, []string{"material"}),
		mk("kr_blender_apply_batch", "Apply batch JSON assignments to Blender.", map[string]any{"assignments_path": str("JSON file path"), "blend": str("Optional headless .blend input"), "output": str("Optional headless .blend output")}, []string{"assignments_path"}),
		mk("kr_blender_assign_region", "Assign PBR materials (from KR DB or Viking library) to specific polygon regions (by height Z, relative Z, normal direction, and/or source slot) in any .blend/.obj/.glb/.fbx mesh, with optional OBJ/GLB/FBX export and EEVEE preview render.", map[string]any{"blend": str("Input .blend path"), "input": str("Input .obj/.glb/.gltf/.fbx path"), "output": str("Output .blend path"), "object": str("Optional mesh object name"), "material": str("Material ID (KR DB or Viking Material folder)"), "slot": num("Target slot index (-1 = append new slot)"), "slot_name": str("Optional new slot material name"), "source_slot": num("Filter polygons by source slot index"), "min_z_rel": num("Relative min height 0..1"), "max_z_rel": num("Relative max height 0..1"), "normal_up_min": num("Min normal.z (e.g. 0.25 for sloped roofs)"), "normal_abs_z_max": num("Max |normal.z| (e.g. 0.2 for vertical walls)"), "rules": str("Optional JSON rules file for multi-region assignment"), "export_obj": str("Optional output .obj path"), "export_glb": str("Optional output .glb path"), "export_fbx": str("Optional output .fbx path"), "render": str("Optional preview PNG render path")}, nil),
		mk("kr_blender_undo", "Undo last operation in connected Blender instance.", map[string]any{"instance": str("Optional instance id")}, nil),
		mk("kr_blender_export_asset", "Export a single material as a Blender Asset .blend file.", map[string]any{"material": str("Material ID"), "output": str("Output directory")}, []string{"material", "output"}),
		mk("kr_blender_export_library", "Export the entire material library as a standalone .blend file.", map[string]any{"output": str("Output .blend path"), "pack_textures": boo("Pack textures")}, []string{"output"}),
		mk("kr_blender_export_mesh", "Export a material mesh with embedded/copied textures as FBX, GLB, OBJ, or all.", map[string]any{"material": str("Material ID"), "format": str("fbx|glb|obj|all"), "output": str("Output directory or file")}, []string{"material"}),
		mk("kr_blender_export_custom_mesh", "Export a deformed OBJ mesh and/or edited texture directory with embedded PBR textures as FBX, GLB, OBJ, or all.", map[string]any{"material": str("Material ID"), "obj": str("Optional deformed OBJ path"), "tex_dir": str("Optional edited textures directory"), "format": str("fbx|glb|obj|all"), "output": str("Output directory or file")}, []string{"material"}),
		mk("kr_texture_sync", "Edit a material BaseColor texture and automatically adapt Normal, Height, Roughness, AO, and Opacity_Mask maps.", map[string]any{"material": str("Material ID"), "basecolor": str("Optional edited BaseColor image"), "brightness": num("Brightness -100..100"), "contrast": num("Contrast -100..100"), "saturation": num("Saturation -100..100"), "hue": num("Hue shift degrees"), "roughness_offset": num("Roughness offset"), "normal_strength": num("Normal strength"), "output": str("Output directory")}, []string{"material"}),
		mk("kr_engine_list", "List procedural mesh generators from KR-Garment-Studio (300 cuts) and KR-Garment-Studio-objekts (100 objects).", map[string]any{"source": str("all|garment|viking"), "search": str("Optional filter query")}, nil),
		mk("kr_engine_generate_viking", "Generate a 3D object mesh via H:\\KR-Garment-Studio-objekts (100 Viking/world generators).", map[string]any{"item": str("Catalog item ID e.g. Langhaustisch or WikingerLanghaus"), "material": str("Primary material name"), "secondary_material": str("Optional secondary material name"), "length": num("Optional length in meters"), "width": num("Optional width in meters"), "height": num("Optional height in meters"), "ornament": num("Optional ornament factor 0..1"), "wear": num("Optional wear factor 0..1"), "texture_resolution": num("512|1024|2048|4096"), "detail": num("1|2|3"), "seed": num("Seed integer"), "output": str("Output directory")}, []string{"item"}),
		mk("kr_engine_generate_garment", "Generate a parametric garment mesh via H:\\KR-Garment-Studio (300 cuts).", map[string]any{"item": str("Garment cut ID e.g. polohemd"), "fit": str("tight|regular|relaxed|oversized"), "lod": num("0|1|2"), "output": str("Output directory")}, []string{"item"}),
		mk("kr_fit_surface", "Conform any source mesh onto any target mesh surface with BVH clearance and Laplacian smoothing.", map[string]any{"target": str("Target mesh path"), "source": str("Source mesh path"), "clearance_mm": num("Clearance in mm"), "smooth": num("Smoothing iterations"), "mode": str("nearest|normal"), "output": str("Output directory")}, []string{"target", "source"}),
		mk("kr_fit_contact", "Generate a rigid form-fitting shell (armor, robot plate, vehicle panel, shroud) over any target mesh.", map[string]any{"target": str("Target mesh path"), "region": str("all|top|front|back|band"), "offset_mm": num("Offset in mm"), "thickness_mm": num("Wall thickness in mm"), "bevel_mm": num("Bevel width in mm"), "smooth": num("Smoothing iterations"), "output": str("Output directory")}, []string{"target"}),
		mk("kr_fit_physics", "Physically drape any flexible surface mesh over any rigid target collider using Blender Cloth physics.", map[string]any{"target": str("Target collider mesh"), "source": str("Flexible source mesh"), "frames": num("Simulation frames"), "collision_mm": num("Collision margin mm"), "output": str("Output directory")}, []string{"target", "source"}),
		mk("kr_fit_rig_transfer", "Transfer armature skeleton and normalized barycentric skinning weights from any rigged mesh to any static mesh.", map[string]any{"rig_source": str("Rigged source file (.glb/.fbx/.blend)"), "target": str("Static target mesh"), "max_influences": num("Max bone weights per vertex"), "smooth": num("Weight smoothing passes"), "output": str("Output directory")}, []string{"rig_source", "target"}),
	}
}

func runMCPServer(c *Core, root string, opts GlobalOpts) int {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 64*1024), 16*1024*1024)
	enc := json.NewEncoder(os.Stdout)

	for sc.Scan() {
		var req MCPReq
		if err := json.Unmarshal(sc.Bytes(), &req); err != nil {
			continue
		}
		if req.Method == "notifications/initialized" {
			continue
		}
		switch req.Method {
		case "initialize":
			_ = enc.Encode(map[string]any{
				"jsonrpc": "2.0", "id": req.ID,
				"result": map[string]any{
					"protocolVersion": "2024-11-05",
					"capabilities":    map[string]any{"tools": map[string]any{}},
					"serverInfo":      map[string]any{"name": "kr-material-studio", "version": appVersion},
				},
			})
		case "tools/list":
			_ = enc.Encode(map[string]any{
				"jsonrpc": "2.0", "id": req.ID,
				"result": map[string]any{"tools": mcpToolDefs()},
			})
		case "tools/call":
			var p struct {
				Name      string         `json:"name"`
				Arguments map[string]any `json:"arguments"`
			}
			_ = json.Unmarshal(req.Params, &p)
			s := func(k string) string {
				if v, ok := p.Arguments[k]; ok && v != nil {
					return fmt.Sprint(v)
				}
				return ""
			}
			callOpts := opts
			if inst := s("instance"); inst != "" {
				callOpts.Instance = inst
			}
			var cmd []string
			switch p.Name {
			case "kr_material_doctor":
				cmd = []string{"doctor"}
			case "kr_material_search":
				cmd = []string{"search", s("query")}
				if v := s("category"); v != "" {
					cmd = append(cmd, "--category", v)
				}
				if v := s("channel"); v != "" {
					cmd = append(cmd, "--channel", v)
				}
				if v := s("resolution"); v != "" {
					cmd = append(cmd, "--resolution", v)
				}
				if p.Arguments["alpha"] == true {
					cmd = append(cmd, "--alpha")
				}
			case "kr_material_list":
				cmd = []string{"library", "list"}
			case "kr_material_inspect":
				cmd = []string{"inspect", s("material")}
			case "kr_material_validate":
				cmd = []string{"validate", s("material")}
			case "kr_material_preview":
				cmd = []string{"preview", s("material")}
				if g := s("geometry"); g != "" {
					cmd = append(cmd, "--geometry", g)
				}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_material_compare":
				cmd = []string{"compare", s("left"), s("right")}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_material_import":
				cmd = []string{"import", s("path")}
			case "kr_material_export":
				cmd = []string{"export", s("material"), "--output", s("output")}
			case "kr_material_rename":
				cmd = []string{"rename", s("material"), s("display_name")}
			case "kr_material_categorize":
				cmd = []string{"categorize", s("material"), s("category")}
			case "kr_material_tag":
				cmd = []string{"tag", s("material")}
				if v := s("add"); v != "" {
					cmd = append(cmd, "--add", v)
				}
				if v := s("remove"); v != "" {
					cmd = append(cmd, "--remove", v)
				}
			case "kr_material_library_stats":
				cmd = []string{"library", "stats"}
			case "kr_material_library_refresh":
				cmd = []string{"library", "refresh"}
			case "kr_fbx_inspect":
				cmd = []string{"fbx", "inspect", s("path")}
			case "kr_fbx_extract":
				cmd = []string{"fbx", "extract", s("path")}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
				if p.Arguments["embedded_only"] == true {
					cmd = append(cmd, "--embedded-only")
				}
				if b := s("backend"); b != "" {
					cmd = append(cmd, "--backend", b)
				}
			case "kr_fbx_import":
				cmd = []string{"fbx", "import", s("path")}
			case "kr_blender_status":
				cmd = []string{"blender", "status"}
			case "kr_blender_instances":
				cmd = []string{"blender", "instances"}
			case "kr_blender_list_objects":
				cmd = []string{"blender", "objects"}
			case "kr_blender_selected_objects":
				cmd = []string{"blender", "selected"}
			case "kr_blender_material_slots":
				cmd = []string{"blender", "slots", "--object", s("object")}
			case "kr_blender_apply_material":
				cmd = []string{"blender", "apply", s("material")}
				if o := s("object"); o != "" {
					cmd = append(cmd, "--object", o)
				}
				if sl := s("slot"); sl != "" {
					cmd = append(cmd, "--slot", sl)
				}
				if bl := s("blend"); bl != "" {
					cmd = append(cmd, "--blend", bl)
				}
				if out := s("output"); out != "" {
					cmd = append(cmd, "--output", out)
				}
			case "kr_blender_apply_batch":
				cmd = []string{"blender", "apply-batch", s("assignments_path")}
				if bl := s("blend"); bl != "" {
					cmd = append(cmd, "--blend", bl)
				}
				if out := s("output"); out != "" {
					cmd = append(cmd, "--output", out)
				}
			case "kr_blender_assign_region":
				cmd = []string{"blender", "assign-region"}
				for _, kv := range [][2]string{
					{"blend", "--blend"}, {"input", "--input"}, {"output", "--output"}, {"object", "--object"},
					{"material", "--material"}, {"tex_dir", "--tex-dir"}, {"slot", "--slot"}, {"slot_name", "--slot-name"},
					{"source_slot", "--source-slot"}, {"source_slot_name", "--source-slot-name"},
					{"min_z", "--min-z"}, {"max_z", "--max-z"}, {"min_z_rel", "--min-z-rel"}, {"max_z_rel", "--max-z-rel"},
					{"normal_up_min", "--normal-up-min"}, {"normal_up_max", "--normal-up-max"}, {"normal_abs_z_max", "--normal-abs-z-max"},
					{"rules", "--rules"}, {"export_obj", "--export-obj"}, {"export_glb", "--export-glb"},
					{"export_fbx", "--export-fbx"}, {"render", "--render"},
				} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			case "kr_blender_undo":
				cmd = []string{"blender", "undo"}
			case "kr_blender_export_asset":
				cmd = []string{"blender", "export-asset", s("material"), "--output", s("output")}
			case "kr_blender_export_library":
				cmd = []string{"blender", "export-library", "--output", s("output")}
				if p.Arguments["pack_textures"] == true {
					cmd = append(cmd, "--pack-textures")
				}
			case "kr_blender_export_mesh":
				cmd = []string{"blender", "export-mesh", s("material")}
				if f := s("format"); f != "" {
					cmd = append(cmd, "--format", f)
				}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_blender_export_custom_mesh":
				cmd = []string{"blender", "export-custom-mesh", "--material", s("material")}
				if obj := s("obj"); obj != "" {
					cmd = append(cmd, "--obj", obj)
				}
				if td := s("tex_dir"); td != "" {
					cmd = append(cmd, "--tex-dir", td)
				}
				if f := s("format"); f != "" {
					cmd = append(cmd, "--format", f)
				}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_texture_sync":
				cmd = []string{"texture", "sync", s("material")}
				if bc := s("basecolor"); bc != "" {
					cmd = append(cmd, "--basecolor", bc)
				}
				for _, kv := range [][2]string{{"brightness", "--brightness"}, {"contrast", "--contrast"}, {"saturation", "--saturation"}, {"hue", "--hue"}, {"roughness_offset", "--roughness-offset"}, {"normal_strength", "--normal-strength"}} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_engine_list":
				cmd = []string{"engine", "list"}
				if src := s("source"); src != "" {
					cmd = append(cmd, "--source", src)
				}
				if q := s("search"); q != "" {
					cmd = append(cmd, "--search", q)
				}
			case "kr_engine_generate_viking":
				cmd = []string{"engine", "generate-viking", "--item", s("item")}
				for _, kv := range [][2]string{
					{"material", "--material"}, {"secondary_material", "--secondary-material"},
					{"length", "--length"}, {"width", "--width"}, {"height", "--height"},
					{"ornament", "--ornament"}, {"wear", "--wear"},
					{"texture_resolution", "--texture-resolution"}, {"detail", "--detail"},
					{"seed", "--seed"}, {"output", "--output"},
				} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			case "kr_engine_generate_garment":
				cmd = []string{"engine", "generate-garment", "--item", s("item")}
				if f := s("fit"); f != "" {
					cmd = append(cmd, "--fit", f)
				}
				if v, ok := p.Arguments["lod"]; ok {
					cmd = append(cmd, "--lod", fmt.Sprint(v))
				}
				if o := s("output"); o != "" {
					cmd = append(cmd, "--output", o)
				}
			case "kr_fit_surface":
				cmd = []string{"fit", "surface-fit", "--target", s("target"), "--source", s("source")}
				for _, kv := range [][2]string{{"clearance_mm", "--clearance-mm"}, {"smooth", "--smooth"}, {"mode", "--mode"}, {"output", "--output"}} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			case "kr_fit_contact":
				cmd = []string{"fit", "contact-fit", "--target", s("target")}
				for _, kv := range [][2]string{{"region", "--region"}, {"offset_mm", "--offset-mm"}, {"thickness_mm", "--thickness-mm"}, {"bevel_mm", "--bevel-mm"}, {"smooth", "--smooth"}, {"output", "--output"}} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			case "kr_fit_physics":
				cmd = []string{"fit", "physics-fit", "--target", s("target"), "--source", s("source")}
				for _, kv := range [][2]string{{"frames", "--frames"}, {"collision_mm", "--collision-mm"}, {"output", "--output"}} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			case "kr_fit_rig_transfer":
				cmd = []string{"fit", "rig-transfer", "--rig-source", s("rig_source"), "--target", s("target")}
				for _, kv := range [][2]string{{"max_influences", "--max-influences"}, {"smooth", "--smooth"}, {"output", "--output"}} {
					if v, ok := p.Arguments[kv[0]]; ok {
						cmd = append(cmd, kv[1], fmt.Sprint(v))
					}
				}
			default:
				_ = enc.Encode(map[string]any{
					"jsonrpc": "2.0", "id": req.ID,
					"result": map[string]any{"isError": true, "content": []map[string]any{{"type": "text", "text": errJSON(exitInvalid, "unknown tool: "+p.Name)}}},
				})
				continue
			}
			code, out := executeCommand(c, root, callOpts, cmd)
			_ = enc.Encode(map[string]any{
				"jsonrpc": "2.0", "id": req.ID,
				"result": map[string]any{
					"isError": code != 0,
					"content": []map[string]any{{"type": "text", "text": out}},
				},
			})
		default:
			_ = enc.Encode(map[string]any{
				"jsonrpc": "2.0", "id": req.ID,
				"error": map[string]any{"code": -32601, "message": "method not found"},
			})
		}
	}
	return exitOK
}

func main() {
	root := resolveProjectRoot()
	opts, cmd := parseFlags(os.Args[1:], root)
	c, err := loadCore(root)
	if err != nil {
		fmt.Println(errJSON(exitInternal, err.Error()))
		os.Exit(exitInternal)
	}
	code, out := executeCommand(c, root, opts, cmd)
	if out != "" {
		os.Exit(printResult(out, code))
	}
	os.Exit(code)
}

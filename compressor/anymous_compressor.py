"""Núcleo do Compressor Anymous.

- Compressão máxima de ficheiros/pastas (XZ -9e, Zstd --ultra -22, etc.)
- Deteção da aceleração de hardware disponível (SIMD, threads, GPU)
- Chave única (SHA-256 do arquivo) registada no keyring do kernel do Linux
"""

from __future__ import annotations

import ctypes
import errno
import hashlib
import os
import shutil
import stat
import subprocess
import tempfile
import threading
import time
from dataclasses import dataclass, field
from typing import Callable, Optional


class CompressionError(Exception):
    """Falha ao comprimir."""


class CompressionCancelled(Exception):
    """Compressão cancelada pelo utilizador."""


class KernelKeyError(Exception):
    """Falha no keyring do kernel."""


# ---------------------------------------------------------------------------
# Formatos / motores de compressão
# ---------------------------------------------------------------------------

ENGINES = {
    "xz": {
        "label": "XZ -9e (LZMA2)",
        "ext": ".xz",
        "args": ["-9e", "-T1", "-c"],
        "tool": "xz",
    },
    "zstd22": {
        "label": "Zstd --ultra -22 --long (SIMD + threads)",
        "ext": ".zst",
        "args": ["--ultra", "-22", "--long=27", "-T2", "-q", "-c"],
        "tool": "zstd",
    },
    "fast": {
        "label": "Zstd -19 (SIMD + threads)",
        "ext": ".zst",
        "args": ["-19", "-T2", "-q", "-c"],
        "tool": "zstd",
    },
}

MODES = {
    "min": {
        "label": "Mínimo absoluto — testa XZ -9e e Zstd -22 e guarda o menor",
        "engines": ["xz", "zstd22"],
        "compare": True,
    },
    "xz": {
        "label": "XZ máximo — LZMA2 -9e (menor tamanho típico)",
        "engines": ["xz"],
        "compare": False,
    },
    "zstd22": {
        "label": "Zstd máximo — --ultra -22 --long (SIMD + threads)",
        "engines": ["zstd22"],
        "compare": False,
    },
    "fast": {
        "label": "Rápido — Zstd -19 (SIMD + threads)",
        "engines": ["fast"],
        "compare": False,
    },
}


# ---------------------------------------------------------------------------
# Utilitários
# ---------------------------------------------------------------------------

def human_size(n: int) -> str:
    """Tamanho legível em português (vírgula decimal)."""
    n = float(n)
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if abs(n) < 1024.0 or unit == "TB":
            if unit == "B":
                return f"{int(n)} B"
            txt = f"{n:.1f}".replace(".", ",")
            return f"{txt} {unit}"
        n /= 1024.0
    return f"{n:.1f} B"


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def _path_size(path: str) -> int:
    if os.path.isfile(path):
        return os.path.getsize(path)
    total = 0
    for root, _dirs, files in os.walk(path):
        for name in files:
            fp = os.path.join(root, name)
            try:
                st = os.lstat(fp)
                if stat.S_ISREG(st.st_mode):
                    total += st.st_size
            except OSError:
                pass
    return total


def _unique_path(dest_dir: str, stem: str, ext: str) -> str:
    candidate = os.path.join(dest_dir, stem + ext)
    i = 1
    while os.path.exists(candidate):
        candidate = os.path.join(dest_dir, f"{stem}.{i}{ext}")
        i += 1
    return candidate


# ---------------------------------------------------------------------------
# Aceleração de hardware
# ---------------------------------------------------------------------------

@dataclass
class HardwareInfo:
    cpu_model: str = "CPU desconhecido"
    cores: int = 0
    threads: int = 0
    simd: list[str] = field(default_factory=list)
    gpu: Optional[str] = None
    gpu_accel: bool = False
    used_accel: str = ""
    lines: list[str] = field(default_factory=list)


_SIMD_FLAGS = [
    ("avx512f", "AVX-512"),
    ("avx2", "AVX2"),
    ("avx", "AVX"),
    ("sse4_2", "SSE4.2"),
    ("sse4_1", "SSE4.1"),
    ("ssse3", "SSSE3"),
    ("sse2", "SSE2"),
    ("aes", "AES-NI"),
]


def _detect_gpu() -> Optional[str]:
    try:
        res = subprocess.run(["lspci"], capture_output=True, text=True, timeout=3)
        for line in res.stdout.splitlines():
            low = line.lower()
            if "vga compatible" in low or "3d controller" in low or "display controller" in low:
                parts = line.split(":", 2)
                if len(parts) == 3:
                    desc = parts[2].strip()
                    desc = desc.replace("Intel Corporation ", "")
                    return desc
    except Exception:
        pass
    return None


def _gpu_has_compression_engine() -> bool:
    """nvCOMP (NVIDIA) ou acelerador Intel QAT disponíveis?"""
    if os.path.exists("/dev/nvidia0"):
        try:
            if ctypes.util.find_library("nvcomp"):
                return True
        except Exception:
            pass
    try:
        res = subprocess.run(["lspci"], capture_output=True, text=True, timeout=3)
        if "quickassist" in res.stdout.lower():
            return True
    except Exception:
        pass
    return False


def detect_hardware() -> HardwareInfo:
    info = HardwareInfo()
    try:
        with open("/proc/cpuinfo", encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        text = ""

    entries = [block for block in text.strip().split("\n\n") if block.strip()]
    info.threads = len(entries) or (os.cpu_count() or 1)
    flags: set[str] = set()
    cores_seen: set[tuple[str, str]] = set()
    for block in entries:
        for line in block.splitlines():
            if line.startswith("model name") and ":" in line:
                info.cpu_model = line.split(":", 1)[1].strip()
            elif line.startswith("flags") and ":" in line:
                flags.update(line.split(":", 1)[1].split())
            elif line.startswith("core id") and ":" in line:
                cores_seen.add(("core", line.split(":", 1)[1].strip()))
    if info.threads:
        info.cores = max(1, info.threads // 2)
    if cores_seen and len(cores_seen) <= info.threads:
        info.cores = min(info.cores or len(cores_seen), len(cores_seen))

    info.simd = [name for flag, name in _SIMD_FLAGS if flag in flags]
    info.gpu = _detect_gpu()
    info.gpu_accel = _gpu_has_compression_engine()

    used = "SIMD do CPU (" + ", ".join(info.simd) + ")" if info.simd else "x86-64"
    if info.threads > 1:
        used += f" + multi-thread ({info.threads} threads lógicos)"
    info.used_accel = used

    info.lines.append(
        f"CPU: {info.cpu_model} · {info.cores} núcleo(s) / {info.threads} thread(s)"
    )
    info.lines.append(
        "Aceleração usada: " + info.used_accel
        + " — Zstd com 2 threads; XZ -9e em 1 thread (melhor taxa)"
    )
    if info.gpu:
        if info.gpu_accel:
            info.lines.append(f"GPU: {info.gpu} — motor de compressão GPU disponível")
        else:
            info.lines.append(
                f"GPU: {info.gpu} — sem motor de compressão GPU (CUDA/nvCOMP/QAT); "
                "a aceleração é feita por SIMD no CPU"
            )
    else:
        info.lines.append("GPU: não detetada — aceleração por SIMD no CPU")
    return info


# ---------------------------------------------------------------------------
# Compressão
# ---------------------------------------------------------------------------

@dataclass
class CompressionResult:
    output_path: str
    engine: str
    engine_label: str
    original_size: int
    output_size: int
    sha256: str
    elapsed: float
    compared: list[tuple[str, int]] = field(default_factory=list)

    @property
    def saved_fraction(self) -> float:
        if self.original_size <= 0:
            return 0.0
        return 1.0 - (self.output_size / self.original_size)


def _tool_args(tool: str) -> list[str]:
    path = shutil.which(tool)
    if path is None:
        raise CompressionError(
            f"Ferramenta '{tool}' não encontrada. Instale o pacote correspondente."
        )
    return [path]


def _kill_procs(procs: list[subprocess.Popen]) -> None:
    for p in procs:
        try:
            if p.poll() is None:
                p.kill()
        except Exception:
            pass
    for p in procs:
        try:
            p.wait(timeout=2)
        except Exception:
            pass


def _run_engine(
    engine_id: str,
    single_file: Optional[str],
    tar_base: Optional[str],
    tar_rels: Optional[list[str]],
    dest_dir: str,
    total_in: int,
    cancel_event: threading.Event,
    progress_cb: Optional[Callable[[float, str], None]],
    stage_index: int,
    stage_count: int,
) -> str:
    """Corre um motor e devolve o caminho do ficheiro temporário produzido."""
    engine = ENGINES[engine_id]
    label = engine["label"]
    tool = _tool_args(engine["tool"])
    argv = tool + engine["args"]

    fd, tmp_path = tempfile.mkstemp(prefix=".anymous-compressor-", suffix=".tmp", dir=dest_dir)
    os.close(fd)
    err_file = tempfile.TemporaryFile()
    out_file = open(tmp_path, "wb")
    procs: list[subprocess.Popen] = []
    tar_err = None
    try:
        if single_file is not None:
            with open(single_file, "rb") as in_f:
                comp = subprocess.Popen(argv, stdin=in_f, stdout=out_file, stderr=err_file)
                procs.append(comp)
                _wait_with_progress(
                    comp, None, tmp_path, total_in, cancel_event, progress_cb,
                    label, stage_index, stage_count, procs,
                )
        else:
            assert tar_base is not None and tar_rels is not None
            tar_bin = _tool_args("tar")
            tar_argv = tar_bin + ["-C", tar_base, "-cf", "-", "--"] + tar_rels
            comp = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=out_file, stderr=err_file)
            tar_err = tempfile.TemporaryFile()
            tar = subprocess.Popen(tar_argv, stdout=comp.stdin, stderr=tar_err)
            procs.extend([comp, tar])
            try:
                comp.stdin.close()
            except Exception:
                pass
            _wait_with_progress(
                comp, tar, tmp_path, total_in, cancel_event, progress_cb,
                label, stage_index, stage_count, procs,
            )

        if cancel_event.is_set():
            raise CompressionCancelled()

        failed = [p for p in procs if p.returncode not in (0, None)]
        if failed:
            err_file.seek(0)
            msg = err_file.read(2000).decode("utf-8", "replace").strip()
            if tar_err is not None:
                tar_err.seek(0)
                tmsg = tar_err.read(2000).decode("utf-8", "replace").strip()
                if tmsg:
                    msg = (msg + " " + tmsg).strip() if msg else tmsg
            raise CompressionError(f"{label} falhou" + (f": {msg}" if msg else "."))

        out_file.close()
        return tmp_path
    except BaseException:
        try:
            out_file.close()
        except Exception:
            pass
        _kill_procs(procs)
        try:
            os.unlink(tmp_path)
        except OSError:
            pass
        raise
    finally:
        try:
            out_file.close()
        except Exception:
            pass
        try:
            err_file.close()
        except Exception:
            pass
        if tar_err is not None:
            try:
                tar_err.close()
            except Exception:
                pass


def _wait_with_progress(
    comp: subprocess.Popen,
    tar: Optional[subprocess.Popen],
    out_path: str,
    total_in: int,
    cancel_event: threading.Event,
    progress_cb: Optional[Callable[[float, str], None]],
    label: str,
    stage_index: int,
    stage_count: int,
    procs: list[subprocess.Popen],
) -> None:
    last_emit = 0.0
    while comp.poll() is None or (tar is not None and tar.poll() is None):
        if cancel_event.is_set():
            _kill_procs(procs)
            raise CompressionCancelled()
        now = time.monotonic()
        if progress_cb is not None and now - last_emit >= 0.12:
            last_emit = now
            try:
                out_size = os.path.getsize(out_path)
            except OSError:
                out_size = 0
            eng_frac = min(0.99, out_size / total_in) if total_in > 0 else 0.5
            overall = (stage_index + eng_frac) / max(1, stage_count)
            progress_cb(overall, f"{label} ({int(overall * 100)}%)")
        time.sleep(0.08)
    # Garantir que o tar também terminou e recolher códigos de saída.
    if tar is not None:
        try:
            tar.wait(timeout=30)
        except subprocess.TimeoutExpired:
            _kill_procs(procs)
            raise CompressionError("O arquivamento tar não terminou.")


def _prepare_inputs(inputs: list[str]) -> tuple[Optional[str], Optional[str], Optional[list[str]], str, str, int]:
    """Valida entradas e devolve (single_file, tar_base, tar_rels, dest_dir, stem, total_in)."""
    if not inputs:
        raise CompressionError("Nenhum ficheiro selecionado.")
    paths = [os.path.abspath(p) for p in inputs]
    for p in paths:
        if not os.path.exists(p):
            raise CompressionError(f"Ficheiro não encontrado: {p}")
    first = paths[0]
    dest_dir = os.path.dirname(first)
    if not os.path.isdir(dest_dir):
        raise CompressionError(f"Pasta de destino inválida: {dest_dir}")
    if not os.access(dest_dir, os.W_OK):
        raise CompressionError(f"Sem permissão de escrita em: {dest_dir}")

    if len(paths) == 1 and os.path.isfile(paths[0]):
        total = _path_size(first)
        return paths[0], None, None, dest_dir, os.path.basename(first), total

    if len(paths) == 1:
        base = os.path.dirname(first)
        rels = [os.path.basename(first)]
        stem = os.path.basename(first) + ".tar"
        total = _path_size(first)
        return None, base, rels, dest_dir, stem, total

    try:
        base = os.path.commonpath([os.path.dirname(p) for p in paths])
    except ValueError:
        base = os.path.dirname(first)
    if not os.path.isdir(base):
        base = os.path.dirname(first)
    rels = [os.path.relpath(p, base) for p in paths]
    first_name = os.path.basename(first)
    if len(paths) == 2:
        stem = f"{first_name}-e-{os.path.basename(paths[1])}"
    else:
        stem = f"{first_name}-e-outros-{len(paths) - 1}"
    stem += ".tar"
    total = sum(_path_size(p) for p in paths)
    return None, base, rels, dest_dir, stem, total


def compress(
    inputs: list[str],
    mode_id: str = "min",
    progress_cb: Optional[Callable[[float, str], None]] = None,
    cancel_event: Optional[threading.Event] = None,
) -> CompressionResult:
    if mode_id not in MODES:
        raise CompressionError(f"Modo desconhecido: {mode_id}")
    mode = MODES[mode_id]
    if cancel_event is None:
        cancel_event = threading.Event()

    single_file, tar_base, tar_rels, dest_dir, stem, total_in = _prepare_inputs(inputs)
    total_in = max(1, total_in)
    engines = mode["engines"]
    started = time.monotonic()

    temps: list[tuple[str, str]] = []  # (engine_id, tmp_path)
    try:
        for idx, engine_id in enumerate(engines):
            if cancel_event.is_set():
                raise CompressionCancelled()
            tmp = _run_engine(
                engine_id, single_file, tar_base, tar_rels, dest_dir, total_in,
                cancel_event, progress_cb, idx, len(engines),
            )
            temps.append((engine_id, tmp))

        if len(temps) == 1:
            winner_engine, winner_tmp = temps[0]
            compared = []
            engine_label = ENGINES[winner_engine]["label"]
        else:
            temps.sort(key=lambda item: os.path.getsize(item[1]))
            winner_engine, winner_tmp = temps[0]
            compared = [(eid, os.path.getsize(tmp)) for eid, tmp in temps]
            loser_labels = ", ".join(
                ENGINES[eid]["label"].split(" (")[0] for eid, _ in temps[1:]
            )
            engine_label = (
                ENGINES[winner_engine]["label"].split(" (")[0]
                + f" (ficou menor que {loser_labels})"
            )

        ext = ENGINES[winner_engine]["ext"]
        final_path = _unique_path(dest_dir, stem, ext)

        umask = os.umask(0)
        os.umask(umask)
        os.chmod(winner_tmp, 0o666 & ~umask)
        os.replace(winner_tmp, final_path)

        for _eid, tmp in temps:
            if tmp != winner_tmp:
                try:
                    os.unlink(tmp)
                except OSError:
                    pass
        temps = []

        if progress_cb is not None:
            progress_cb(1.0, "Concluído")
        digest = sha256_file(final_path)
        return CompressionResult(
            output_path=final_path,
            engine=winner_engine,
            engine_label=engine_label,
            original_size=total_in,
            output_size=os.path.getsize(final_path),
            sha256=digest,
            elapsed=time.monotonic() - started,
            compared=compared,
        )
    except BaseException:
        for _eid, tmp in temps:
            try:
                os.unlink(tmp)
            except OSError:
                pass
        raise


# ---------------------------------------------------------------------------
# Keyring do kernel (chave única = SHA-256 guardado pelo kernel)
# ---------------------------------------------------------------------------

KEY_SPEC_USER_KEYRING = -4
KEYCTL_REVOKE = 3
KEYCTL_READ = 11
KEYCTL_INVALIDATE = 21
KEY_PREFIX = "anymous-compressor"

# x86_64; confirmado neste sistema
SYS_ADD_KEY = 248
SYS_KEYCTL = 250


def _syscall_add_key(key_type: str, desc: str, payload: bytes, ringid: int) -> int:
    libc = ctypes.CDLL(None, use_errno=True)
    fn = libc.syscall
    fn.restype = ctypes.c_long
    fn.argtypes = [ctypes.c_long] + [ctypes.c_ulong] * 5
    t = ctypes.create_string_buffer(key_type.encode())
    d = ctypes.create_string_buffer(desc.encode())
    p = ctypes.create_string_buffer(payload, len(payload))
    res = fn(
        SYS_ADD_KEY,
        ctypes.addressof(t),
        ctypes.addressof(d),
        ctypes.addressof(p),
        len(payload),
        ringid & 0xFFFFFFFF,
    )
    if res < 0:
        err = ctypes.get_errno()
        raise KernelKeyError(f"add_key: {os.strerror(err)}")
    return int(res)


def _syscall_keyctl(cmd: int, a2: int = 0, a3: int = 0, a4: int = 0, a5: int = 0) -> int:
    libc = ctypes.CDLL(None, use_errno=True)
    fn = libc.syscall
    fn.restype = ctypes.c_long
    fn.argtypes = [ctypes.c_long] + [ctypes.c_ulong] * 5
    res = fn(SYS_KEYCTL, cmd, a2 & 0xFFFFFFFF, a3, a4, a5)
    if res < 0:
        err = ctypes.get_errno()
        raise KernelKeyError(f"keyctl: {os.strerror(err)}")
    return int(res)


@dataclass
class KernelKey:
    serial: int
    description: str
    keyring: str = "keyring do utilizador (@u)"


def kernel_key_add(sha256_hex: str, archive_name: str) -> KernelKey:
    """Cria/atualiza uma chave 'user' no keyring do kernel com o hash único."""
    safe_name = archive_name
    if len(safe_name) > 96:
        safe_name = safe_name[:93] + "…"
    desc = f"{KEY_PREFIX}:{safe_name}:{sha256_hex}"
    payload = sha256_hex.encode("ascii")
    serial = _syscall_add_key("user", desc, payload, KEY_SPEC_USER_KEYRING)
    return KernelKey(serial=serial, description=desc)


def kernel_key_read(serial: int) -> str:
    libc = ctypes.CDLL(None, use_errno=True)
    fn = libc.syscall
    fn.restype = ctypes.c_long
    fn.argtypes = [ctypes.c_long] + [ctypes.c_ulong] * 5
    buf = ctypes.create_string_buffer(4096)
    res = fn(SYS_KEYCTL, KEYCTL_READ, serial & 0xFFFFFFFF, ctypes.addressof(buf),
             len(buf), 0)
    if res < 0:
        err = ctypes.get_errno()
        raise KernelKeyError(os.strerror(err))
    return buf.raw[:res].decode("utf-8", "replace")


def kernel_key_verify(serial: int, expected_sha256: str) -> tuple[bool, str]:
    try:
        payload = kernel_key_read(serial).strip()
    except KernelKeyError as e:
        return False, f"Chave não encontrada no kernel ({e}). Pode ter expirado após reiniciar."
    if payload != expected_sha256:
        return False, "A chave no kernel não corresponde ao hash esperado."
    return True, "Chave válida no kernel: o hash guardado coincide com o arquivo."


def kernel_key_remove(serial: int) -> tuple[bool, str]:
    try:
        _syscall_keyctl(KEYCTL_INVALIDATE, serial, 0, 0, 0)
    except KernelKeyError as e:
        return False, f"Não foi possível remover a chave: {e}"
    return True, "Chave removida do keyring do kernel."

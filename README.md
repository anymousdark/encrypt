<div align="center">

# Encrypt

**Gestor de ficheiros do Anymous OS** — Nautilus 48.3 com encriptação GPG no
menu de contexto.

[![Base](https://img.shields.io/badge/base-Nautilus%2048.3-1b1f29?style=flat-square)](#)
[![GTK](https://img.shields.io/badge/GTK-4-4a5568?style=flat-square)](#)
[![Anymous](https://img.shields.io/badge/Anymous-18.2-e28d33?style=flat-square)](https://github.com/anymousdark/anymous-os)

[![Baixar .deb](https://img.shields.io/badge/Baixar-.deb-f6b25c?style=for-the-badge&logo=debian&logoColor=white)](https://github.com/anymousdark/encrypt/releases/latest)
[![Código](https://img.shields.io/badge/C%C3%B3digo-patch-2ea44f?style=for-the-badge&logo=git&logoColor=white)](encrypt-anymous.patch)

</div>

O **Encrypt** é o Nautilus 48.3 do GNOME recompilado com duas funções extra:

- **Encriptar…** no menu de contexto: encripta os ficheiros selecionados com
  GPG simétrico (AES-256) para `<ficheiro>.gpg`. Pastas são primeiro
  empacotadas em `.tar.gz` (o tar é apagado após a encriptação).
- **Desencriptar**: restaura `.gpg` para o nome original (com sufixo se já
  existir).

Além disso, a app chama-se **Encrypt**, usa o ícone próprio (cadeado âmbar) e
o binário `encrypt` (uma ligação para `nautilus`).

## Instalar

```bash
wget https://github.com/anymousdark/encrypt/releases/latest/download/encrypt_48.3-anymous1_amd64.deb
sudo apt install ./encrypt_48.3-anymous1_amd64.deb
```

O pacote instala em `/usr/local`, por isso **coexiste** com o Nautilus do
sistema (`/usr/bin/nautilus`): `/usr/local/bin` e `/usr/local/share` têm
precedência.

## Construir a partir do código

```bash
./build.sh
```

O script descarrega o código-fonte do Nautilus 48.3 do espelho Debian, aplica
`encrypt-anymous.patch`, compila com meson/ninja e instala em `/usr/local`.

Dependências (Debian 13):

```bash
sudo apt install libadwaita-1-dev libcloudproviders-dev libfontconfig-dev \
  libgexiv2-dev libglib2.0-dev libgnome-autoar-0-dev libgnome-desktop-4-dev \
  libgstreamer-plugins-base1.0-dev libgtk-4-dev libpango1.0-dev \
  libportal-gtk4-dev libselinux1-dev libtinysparql-dev \
  libtracker-sparql-3.0-dev meson ninja-build shared-mime-info \
  desktop-file-utils libgirepository1.0-dev gir1.2-gio-2.0-dev
```

## Estrutura

```text
.
├── README.md
├── build.sh                  # descarrega, aplica o patch, compila e instala
└── encrypt-anymous.patch     # alterações sobre o Nautilus 48.3
```

## Notas

- O Nautilus original continua intacto: para voltar a ele basta usar
  `/usr/bin/nautilus` ou remover o pacote `encrypt`.
- O `id` D-Bus continua `org.gnome.Nautilus` (compatibilidade com os portais e
  com o `FileManager1`).
- A encriptação corre com a identidade do utilizador; operações em pastas do
  sistema pedem a senha de administrador pelo polkit, como o Nautilus normal.

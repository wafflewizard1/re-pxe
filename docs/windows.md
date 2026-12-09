# Windows client and WinPE

Windows client/WinPE 0.14.7 adds Dell Intel RST/VMD **RAID On** boot support.
The WinPE image needs the matching signed controller INF to discover the disk.
`tools/curate_dell_raid.py` extracts a pinned Dell storage pack for that purpose;
pass its `Drivers` directory to `Build-WinPE.ps1 -DriverDirectory`, or service a
copy of the PXE WIM with DISM. Keep the original signed package files together.

Before formatting, the client identifies active Intel RST/VMD OEM controllers
on Dell hardware and exports their current packages from the WinPE driver store.
It checks the Microsoft-trusted INF and SYS signatures, retains the active INF
hash, locks the exported files and applies firmware inspection. It adds those
required packages to the installed Windows image and its WinRE image before
first boot. Failed export, validation or required servicing stops the install;
an export failure occurs before disk preparation. No BIOS mode or array setup
is changed. AHCI/native NVMe systems do not need this carryover.

The first rollout covers Dell client Intel RST/VMD, including the Latitude 5430
generation; AMD RAID, PERC and VROC controllers are outside this pack. Physical
Dell validation is required. `re-pxe.exe boot-storage-status` is a read-only
controller/driver diagnostic. Reports record driver identity and Windows/WinRE
servicing separately from the regular model driver library. The curated pack
must not be declared model-tested merely because it passed servicing checks.

Windows client/WinPE 0.14.4 adds **Skip firmware updates**, enabled by default.
The Windows install step in a routine pins this option; republish the routine to
save an explicit override. The installed Windows driver console also has a
checkbox for the next driver pass. Changing it pauses the automatic countdown
and saves the choice across restarts. Ordinary Ethernet, storage and other
device drivers continue to install.

Before DISM offline servicing or PnPUtil installation, the client inspects each
selected INF. It skips packages with the Windows Firmware class/class GUID,
UEFI firmware-resource targets, or firmware update registry directives. This
includes BIOS/UEFI and standard Windows-packaged device firmware updates, such
as SSD and dock firmware. Filenames and descriptions alone do not classify a
package as firmware. Local INF installs obey the same option. The final JSON
and PDF record the policy and skipped packages, separately from failed drivers;
a skip does not request a driver reboot.
Packages that use `CopyINF` to stage a firmware INF are also skipped, including
transitive references, so an ordinary component package cannot queue a firmware
update indirectly. Relative subdirectories are supported, with each dependency
resolved relative to its referring INF. Absolute paths, parent traversal and
reparse points remain excluded. In 0.14.5, incomplete or uninspectable packages
are skipped with reason `firmware-inspection-unavailable` and an `inspectionError`
in the report; other drivers continue. This includes exported Intel graphics
packages missing their referenced DisplayAudio companion files. Supply a complete
driver package to install those drivers while keeping firmware filtering enabled.
An explicitly required boot driver excluded by this policy also stops for
review; choose a driver-only package or allow its firmware dependency.

The option controls packages installed by re-pxe. It cannot cancel firmware
already queued by an existing image, Windows or a separate vendor updater, and
does not disable normal Windows updates after customer handoff. Nonstandard
flashers bundled inside ordinary vendor driver installers are outside the
standard firmware-INF classification. Older WinPE is rejected when a routine
requests firmware filtering; use updated boot media for that routine.

Microsoft documents the [firmware INF format](https://learn.microsoft.com/windows-hardware/drivers/bringup/authoring-an-update-driver-package).

An opt-in [Windows-only Secure Boot candidate](windows-secure-boot.md) is available
for testing with signed iPXE/shim and managed WinPE. It uses a separate DHCP boot
entry and does not replace the regular ShredOS-capable path.

Windows routines can publish without a selected or validated PXE media release.
Select your published WIM in an enabled Windows preset and publish the routine.
If no PXE bundle is selected, the server attempts to boot that uploaded WIM
directly through bundled iPXE wimboot, using the preset's selected image index.
The WIM is served using a temporary ticket scoped to that routine run.

Your image controls boot compatibility, startup scripts and completion behavior.
The server does not certify that a published installation WIM can run as a RAM
boot image. Direct boot does not add the re-pxe client to your image or mark the
routine complete automatically. Bootable custom WinPE images can provide their
own startup; a regular install.wim remains usable as an installation image with
the optional managed workflow below.

## Optional managed deployment

The managed re-pxe installation workflow uses **two separate images**:

- `install.wim` is the Windows image to install. An AMD64 `install.wim` from
  Windows installation media is the right type of file; choose and review its
  edition/index in the portal. Custom captured images must be generalized offline.
- `boot.wim` is a separate WinPE environment containing the re-pxe client. Build
  it with the Microsoft ADK and publish the resulting PXE bundle below.

Uploading `install.wim` and running `deploy/setup.py` do not create WinPE. Setup
publishes the iPXE loader and includes ShredOS, so erasure-only routines can run
without Windows media. A separately selected WinPE bundle is used when present,
regardless of its validation flag. The portal does not build Microsoft WinPE.

## Build the client and WinPE

Build the current native client on a Linux Docker workstation:

```sh
python3 tools/build_client.py
```

The build runs native unit checks before cross-compiling Windows executables.
Copy `.local/client` and `client/media` to a Windows ADK build workstation. Install
the Microsoft ADK Deployment Tools and WinPE add-on using
`client/media/Install-WorkstationTools.ps1` or your existing ADK installation.

Copy the server’s **public** CA certificate to the workstation and calculate its
SHA-256 with `Get-FileHash`. Run PowerShell as administrator:

```powershell
.\client\media\Build-WinPE.ps1 `
  -Client C:\re-pxe\artifacts\re-pxe.exe `
  -Tests C:\re-pxe\artifacts\repxe_core_tests.exe `
  -WorkDirectory C:\re-pxe\WinPE-current `
  -Output C:\re-pxe\re-pxe-current-amd64.iso `
  -TrustedServerCertificate C:\re-pxe\server-public-ca.crt `
  -TrustedServerCertificateSha256 REVIEWED_SHA256
```

Choose new work/output paths for each build. This script produces file artifacts;
it does not format a USB drive or install Windows. Use normal media without lab
startup switches for deployment. Copy the PXE files from the generated work
directory (no ISO mounting is required):

```powershell
New-Item -ItemType Directory -Path C:\re-pxe\pxe-files
Copy-Item C:\re-pxe\WinPE-current\media\sources\boot.wim C:\re-pxe\pxe-files\boot.wim
Copy-Item C:\re-pxe\WinPE-current\media\Boot\BCD C:\re-pxe\pxe-files\BCD
Copy-Item C:\re-pxe\WinPE-current\media\Boot\boot.sdi C:\re-pxe\pxe-files\boot.sdi
Copy-Item C:\re-pxe\WinPE-current\media\EFI\Boot\bootx64.efi C:\re-pxe\pxe-files\bootx64.efi
```

Copy these four files into `.local/pxe` on the Linux server. Copy the ISO's
builder manifest, `re-pxe-current-amd64.iso.json`, to `.local/pxe` too. Keep the
original ISO and manifest together on the build workstation. The stock
`sources/boot.wim` from a Windows USB stick does not contain the re-pxe client.

## Publish the boot media

Stage pinned wimboot using `python3 tools/build_wimboot.py`. Build the current iPXE
loader with `python3 tools/build_pxe_bootloader.py --address YOUR_SERVER_IP` on the
server. The loader build also stages matching files, source metadata and licenses in
`.local/pxe`. Run the wimboot staging tool on the same server so this directory
contains every required publication artifact.

Run the following from the Linux checkout, using a Python virtual environment
with `tools/requirements.txt` installed. Replace `SERVER`, `USER` and
`/absolute/re-pxe/path` with the server's SSH address, SSH user and checkout path.
The checkout path is not the container's `/data` path. These commands also work
when publishing back to the same server over SSH.

```sh
python3 -m pip install -r tools/requirements.txt
python3 tools/publish_client.py \
  --host SERVER --user USER --server-directory /absolute/re-pxe/path
python3 tools/publish_pxe.py \
  --host SERVER --user USER --server-directory /absolute/re-pxe/path \
  --media-manifest .local/pxe/re-pxe-current-amd64.iso.json --stage-only
```

The helpers prompt for the SSH password and require the server's host key in
your known-hosts file. Staging verifies the server copies and retains existing
selected media. Test the normal WinPE ISO on disposable file-backed fixtures and
supported client models. After acceptance, publish the validated bundle:

```sh
python3 tools/publish_pxe.py \
  --host SERVER --user USER --server-directory /absolute/re-pxe/path \
  --media-manifest .local/pxe/re-pxe-current-amd64.iso.json --validated
```

These helpers verify artifacts and retain immutable existing releases. Do not
manually create or edit `data/boot/pxe/current.json` to bypass the media check.
Return to **Setup wizard → Components** and publish your existing routine draft.
The media validation flag does not gate routine publication. DHCP stays on
`pxe/snponly.efi`; no new DHCP filename is required.

## Driver reboot resume

Deployment installs the persistent `repxeCompletion` startup entry in the
destination SOFTWARE hive before the first Windows boot. Its expandable path
uses the installed Windows system drive, independently of WinPE drive letters.
The Audit answer file also launches completion, and the console keeps a single
active window when both launches run. Each requested driver restart rearms the
entry; terminal cleanup removes only re-pxe's entry. A startup validation failure
shows a visible error instead of closing its console immediately.

Audit completion remains bound to the installed re-pxe executable and the
original disk and Windows partition. Windows servicing can replace
`Windows\System32\ntoskrnl.exe` after provisioning. A changed kernel is accepted
only when Windows verifies its embedded or registered catalog signature and the
signer chains to a Microsoft root. Verification uses cached local trust material
so it can run offline. Unsigned, tampered, or unverifiable replacements stop
completion with a specific error. The original kernel hash remains in the state
as image provenance; `windowsKernelBinding` records the verified current hash.
`completion-status` performs these checks without updating the state file.
The verified kernel evidence is kept separately from the mutable action state.
Reloading that state before scans, uploads or Finish preserves current saved
progress and reapplies runtime-verified evidence, even when an older or freshly
provisioned state file has no `windowsKernelBinding` field yet.

## Prepare the installation image and routine

In a routine's Windows step, **Auto unless multiple drives** automatically selects
the sole eligible Windows installation drive and starts the existing five-second
countdown. When more than one eligible drive is detected, installation waits for
the technician to select a drive on the PC or in the portal. Removable, read-only
and unidentified drives excluded by WinPE do not count. Earlier erasure bindings
still restrict which drive can be selected. No eligible drive stops installation.
This is the default for new Windows steps; existing published routines retain
their policy until edited and republished. It uses the existing WinPE 0.12.11+
selection protocol, so current clients do not need new media.


Upload your generalized AMD64 Windows image in the portal, select its image index,
review its validation and publish it. Create an enabled Windows preset, then use
that preset in a Windows step of a published routine. Driver packages can be added
through the portal; matching reviewed server drivers and local signed INFs are supported.
Client 0.14.3 and later supports native completion reports up to 10 MiB, with
the original queued SHA-256 integrity and server acknowledgement checks intact.
Oversized reports have a separate size error. Local completion state allows
additional delivery diagnostics; ordinary configuration files retain their limit.

The client does not search Windows Update. Remaining device problems stay visible
for technician review before Finish setup. Older preset update fields are accepted
for compatibility and ignored by client 0.14.2 and later.

The Windows image upload's SHA-256 field is optional. Leave it blank and the
server calculates and records the hash while validating the uploaded WIM.
Providing an expected hash also checks that the uploaded bytes match it and
enables automatic portal upload resume. Without an expected hash, reselecting a
file starts a new upload so a different file with the same name and size cannot
be mixed with a partial upload. Driver ZIP uploads still require a hash.

Native capture/deployment rejects running Windows. Build on a Windows workstation;
perform capture/deployment from WinPE on an explicitly selected target. For automated
tests use only disposable file-backed VM disks, never physical host storage.

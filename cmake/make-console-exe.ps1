# Multiplayer edition (v4.10): OpenLoco.exe is a Windows (GUI) program, so players no longer get a
# terminal full of log lines next to the game - unsettling for non-technical players. Developers
# who want to watch the log live use OpenLoco-Konsole.exe: the very same binary with the PE
# subsystem field switched to "console". Same code, same pdb (the pdb signature is unchanged),
# so CRASH-STACK lines resolve for both.
param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Target
)
$bytes = [System.IO.File]::ReadAllBytes($Source)
$peOffset = [System.BitConverter]::ToInt32($bytes, 0x3C)
if ($bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45) { throw "$Source is not a PE file" }
# Optional header starts 24 bytes after "PE\0\0"; the subsystem field is at offset 68 in it
# (the same for PE32 and PE32+). 2 = Windows GUI, 3 = Windows console.
$subsystem = $peOffset + 24 + 68
$bytes[$subsystem] = 3
$bytes[$subsystem + 1] = 0
[System.IO.File]::WriteAllBytes($Target, $bytes)

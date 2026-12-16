# Patch: Read and write psarc tables of contents under Wine/Proton.
#
# The ToC is AES-CFB with a 128-bit segment. .NET's own CFB sets the segment size through bcrypt's
# "MessageBlockLength" property, which Wine's bcrypt doesn't support, so every encrypted psarc failed to open
# there with "The current platform does not support the specified feedback size". The patch builds the same
# cipher on single-block AES-ECB, which Wine supports: each 16-byte block is XORed with the encryption of the
# previous ciphertext block, starting from the zero IV. The bytes are identical to .NET's CFB-128.
#
# It also closes the file when PSARC.OpenFile fails to read it. The stream is opened exclusive, so a failed
# open left the archive locked until the stream was finalized, and the next attempt reported it as in use by
# another process.

param([string]$RepoDir)

$ErrorActionPreference = "Stop"

function Edit-Exact([string]$Path, [string]$Old, [string]$New) {
    $Content = (Get-Content $Path -Raw) -replace "`r`n", "`n"
    $Old = $Old -replace "`r`n", "`n"
    $New = $New -replace "`r`n", "`n"
    $Index = $Content.IndexOf($Old)
    if ($Index -lt 0 -or $Content.IndexOf($Old, $Index + 1) -ge 0) {
        throw "wine-psarc-cipher: expected exactly one match in $Path; upstream changed, review the patch"
    }
    Set-Content $Path ($Content.Substring(0, $Index) + $New + $Content.Substring($Index + $Old.Length)) -NoNewline
}

$Crypto = Join-Path $RepoDir "src/Rocksmith2014.PSARC/Cryptography.fs"

Edit-Exact $Crypto @'
let private createAes () =
    Aes.Create()
    |> apply (fun aes ->
        aes.Key <- psarcKey
        aes.Mode <- CipherMode.CFB
        aes.BlockSize <- 128
        aes.FeedbackSize <- 128
        aes.Padding <- PaddingMode.Zeros)

let private getEncryptStream (output: Stream) =
    use aes = createAes ()
    let encryptor = aes.CreateEncryptor(psarcKey, Array.zeroCreate<byte> 16)
    new CryptoStream(output, encryptor, CryptoStreamMode.Write, true)

/// Decrypts a PSARC header from the input stream.
let decrypt (input: Stream) (length: int32) =
    use aes = createAes ()
    let cipherTextLength = aes.GetCiphertextLengthCfb(length, PaddingMode.Zeros, 128)

    let buffer = Array.zeroCreate<byte> cipherTextLength
    let bytesRead = input.Read(buffer, 0, length) in assert (bytesRead = length)
    let decrypted = aes.DecryptCfb(buffer, Array.zeroCreate<byte> 16, PaddingMode.Zeros, 128)

    // Ignore the zero padding (length < cipherTextLength)
    new MemoryStream(decrypted, 0, length)

/// Encrypts a plain PSARC header from the input stream into the output stream.
let encrypt (input: Stream) (output: Stream) =
    using (getEncryptStream output) input.CopyTo
'@ @'
let private blockSize = 16

let private paddedLength (length: int) =
    (length + blockSize - 1) / blockSize * blockSize

/// AES-CFB with a 128-bit segment and a zero IV, built on single-block ECB because Wine's bcrypt can't set
/// the CFB segment size. data's length is a multiple of the block size.
let private cfb128 (encrypting: bool) (data: byte array) =
    use aes = Aes.Create()
    aes.Key <- psarcKey
    let output = Array.zeroCreate<byte> data.Length
    let feedback = Array.zeroCreate<byte> blockSize
    let keystream = Array.zeroCreate<byte> blockSize

    for offset in 0 .. blockSize .. data.Length - 1 do
        aes.EncryptEcb(ReadOnlySpan<byte>(feedback), Span<byte>(keystream), PaddingMode.None) |> ignore

        for i in 0 .. blockSize - 1 do
            output[offset + i] <- data[offset + i] ^^^ keystream[i]

        Array.blit (if encrypting then output else data) offset feedback 0 blockSize

    output

/// Decrypts a PSARC header from the input stream.
let decrypt (input: Stream) (length: int32) =
    let buffer = Array.zeroCreate<byte> (paddedLength length)
    let bytesRead = input.Read(buffer, 0, length) in assert (bytesRead = length)
    let decrypted = cfb128 false buffer

    // Ignore the zero padding (length < padded length)
    new MemoryStream(decrypted, 0, length)

/// Encrypts a plain PSARC header from the input stream into the output stream, zero-padded to whole blocks.
let encrypt (input: Stream) (output: Stream) =
    use plain = new MemoryStream()
    input.CopyTo(plain)
    let buffer = Array.zeroCreate<byte> (paddedLength (int plain.Length))
    plain.ToArray().CopyTo(buffer, 0)
    let encrypted = cfb128 true buffer
    output.Write(encrypted, 0, encrypted.Length)
'@

$Psarc = Join-Path $RepoDir "src/Rocksmith2014.PSARC/PSARC.fs"

Edit-Exact $Psarc @'
    static member OpenFile(path: string) =
        Utils.openFileStreamForPSARC path
        |> PSARC.Read
'@ @'
    static member OpenFile(path: string) =
        let stream = Utils.openFileStreamForPSARC path

        try
            PSARC.Read stream
        with _ ->
            stream.Dispose()
            reraise ()
'@

Write-Host "    Patched: Cryptography.fs (CFB-128 on ECB), PSARC.fs (OpenFile closes the file when reading fails)"

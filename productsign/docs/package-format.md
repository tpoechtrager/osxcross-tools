# What it writes

The layout was measured with Apple's productsign on macOS 26 and with synthetic identities:

- The table of contents is written again in libxml2's layout (one space per level), with the
  signing time as `<creation-time>`; the signature elements come first, then the old elements in
  their order with their attributes.  
  Unknown elements and attributes stay.  
  Comments and
  processing instructions of the old table, and heap data that no element refers to, are dropped.
- The heap starts with the SHA-1 of the compressed table (20 bytes), the RSA signature (the size
  of the key), and the CMS signature in a slot of 6144 bytes (9216 with a time-stamp), filled up
  with zeros.  
  The members follow in their old order with their old bytes.
- An existing signature is replaced.

The compressed bytes of the table differ from Apple's, because the deflate code differs, and the
base64 of the certificates is wrapped with LF where Apple's tool writes CR LF.  
Apple's tool also
writes each `<name>` twice, which this one does not. macOS's `pkgutil --check-signature` accepts
the output (measured with a test root that the system trusts).  
The output is not byte for byte the same as Apple's.

The signing is refused, with nothing written, for members that share or overlap a range of the
heap, a range outside of the archive, an element other than `<data>` and `<ea>` that refers to the
heap, and a CMS signature that does not fit its slot.  
The output file is written under a temporary
name and renamed when it is complete; an existing output is replaced (Apple's tool does the same,
also for a read-only file or a symbolic link).  
The input is never the output, also through links, and a directory is not taken as the output.

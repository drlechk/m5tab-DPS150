"""Give the hosted descriptor input section a conventional ELF name.

esp-idf-size's map parser skips input section names without a leading dot,
causing a false address warning on the next .rodata section. Keep the linker
scheme and SURROUND symbols unchanged so ESP-Hosted still discovers features.
"""
from pathlib import Path

HEADER = 'managed_components/espressif__esp_hosted/host/eh_host_autoinit/include/eh_host_auto_init.h'
FRAGMENT = 'managed_components/espressif__esp_hosted/host/eh_host_feat_descs.lf'
EDITS = ((HEADER, 'section("eh_host_feat_descs")', 'section(".eh_host_feat_descs")'),
         (FRAGMENT, '\n    eh_host_feat_descs\n', '\n    .eh_host_feat_descs\n'))


def patch(root):
    pending = []
    for relative, old, new in EDITS:
        path = Path(root) / relative
        text = path.read_text()
        if new in text:
            continue
        if text.count(old) != 1:
            raise RuntimeError(f'ESP-Hosted source changed; review section-name patch: {relative}')
        pending.append((path, text.replace(old, new, 1)))
    for path, text in pending:
        path.write_text(text)
    if pending:
        print('[Host ELF] Named descriptor section .eh_host_feat_descs; registry symbols preserved')


if __name__ == '__main__':
    import sys
    patch(sys.argv[1])

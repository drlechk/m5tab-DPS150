"""Recover from SDIO allocation pressure without rebooting ESP-Hosted 3.0.2."""
from pathlib import Path

TX_OLD = '\t\t\tsendbuf = sdio_buffer_alloc(MEMSET_REQUIRED);'
TX_PREVIOUS = '''\t\t\t/* PMK: retain this frame while transient pool pressure clears. */
\t\t\tsendbuf = sdio_buffer_alloc(MEMSET_REQUIRED);
\t\t\tfor (unsigned retry = 0; !sendbuf && s_running && retry < 100; ++retry) {
\t\t\t\teh_host_port_task_delay_ms(10);
\t\t\t\tsendbuf = sdio_buffer_alloc(MEMSET_REQUIRED);
\t\t\t}
\t\t\tif (!sendbuf && s_running) {
\t\t\t\tESP_LOGE(TAG, "TX buffer unavailable after retries; restarting host");
\t\t\t\teh_host_port_restart_host();
\t\t\t}'''
RX_OLD = '''\t\trxbuff = sdio_rx_get_buffer(len_from_slave);
\t\tif (!rxbuff) {
\t\t\tESP_LOGW(TAG, "rx_get_buffer(%lu) failed; skipping read",
\t\t\t         (unsigned long)len_from_slave);
\t\t\tSDIO_DRV_UNLOCK();
\t\t\tcontinue;
\t\t}'''
RX_PREVIOUS = '''\t\t/* PMK: interrupt already cleared; retry this unread packet in place. */
\t\trxbuff = sdio_rx_get_buffer(len_from_slave);
\t\tfor (unsigned retry = 0; !rxbuff && s_running && retry < 100; ++retry) {
\t\t\tSDIO_DRV_UNLOCK();
\t\t\teh_host_port_task_delay_ms(10);
\t\t\tSDIO_DRV_LOCK();
\t\t\trxbuff = sdio_rx_get_buffer(len_from_slave);
\t\t}
\t\tif (!rxbuff) {
\t\t\tSDIO_DRV_UNLOCK();
\t\t\tif (s_running) {
\t\t\t\tESP_LOGE(TAG, "RX buffer unavailable after retries; restarting host");
\t\t\t\teh_host_port_restart_host();
\t\t\t}
\t\t\tcontinue;
\t\t}'''

TX_NEW = '''\t\t\t/* FilterLab: bounded retry, then upstream drop/cleanup; OOM is not a bus failure. */
\t\t\tsendbuf = sdio_buffer_alloc(MEMSET_REQUIRED);
\t\t\tfor (unsigned retry = 0; !sendbuf && s_running && retry < 10; ++retry) {
\t\t\t\teh_host_port_task_delay_ms(10);
\t\t\t\tif (s_running) sendbuf = sdio_buffer_alloc(MEMSET_REQUIRED);
\t\t\t}'''
RX_NEW = '''\t\t/* FilterLab: IRQ already cleared; keep this unread frame until DMA RAM is available.
\t\t * Release the bus while waiting so TX/drain tasks can free buffers. Never
\t\t * skip unread bytes or wait for another IRQ that may never arrive. */
\t\trxbuff = sdio_rx_get_buffer(len_from_slave);
\t\tfor (unsigned retry = 0; !rxbuff && s_running; ++retry) {
\t\t\tif (retry % 100 == 0)
\t\t\t\tESP_LOGW(TAG, "RX DMA allocation pending (%lu bytes); waiting without host reset",
\t\t\t\t         (unsigned long)len_from_slave);
\t\t\tSDIO_DRV_UNLOCK();
\t\t\teh_host_port_task_delay_ms(50);
\t\t\tSDIO_DRV_LOCK();
\t\t\tif (s_running) rxbuff = sdio_rx_get_buffer(len_from_slave);
\t\t}
\t\tif (!rxbuff || !s_running) {
\t\t\tSDIO_DRV_UNLOCK();
\t\t\tcontinue;
\t\t}'''

STREAM_OLD = """	do {
		if (!is_valid_sdio_rx_packet(buf, &len, &offset)) {
			/* Drop rest of stream"""
STREAM_NEW = """	const uint32_t transfer_size = buf_len;
	do {
		if (buf_len < sizeof(struct esp_payload_header)) {
			/* A packet-mode sender can finish a frame with zero word padding. */
			if (buf_len < transfer_size && buf_len <= 3 && !(transfer_size & 3u)) {
				uint32_t i = 0;
				while (i < buf_len && buf[i] == 0) ++i;
				if (i == buf_len) return ESP_OK;
			}
			ESP_LOGE(TAG, "stream-rx incomplete header: remaining=%lu", (unsigned long)buf_len);
			return ESP_FAIL;
		}
		const struct esp_payload_header *header = (const struct esp_payload_header *)buf;
		uint32_t frame_size = (uint32_t)le16toh(header->len) + le16toh(header->offset);
		if (frame_size > buf_len || !is_valid_sdio_rx_packet(buf, &len, &offset)) {
			/* Drop rest of stream"""
SOURCE = 'managed_components/espressif__esp_hosted/host/mcu/eh_host_mcu_transport/src/eh_host_bus_sdio.c'


def patched(text):
    for old, previous, new in ((TX_OLD, TX_PREVIOUS, TX_NEW), (RX_OLD, RX_PREVIOUS, RX_NEW)):
        if text.count(new) == 1:
            continue
        # Match the entire previous patch BEFORE the original one-line TX
        # allocation, which is also present inside that patch.
        before = previous if previous in text else old
        if text.count(before) != 1:
            raise RuntimeError('ESP-Hosted SDIO source changed; review allocation recovery patch')
        text = text.replace(before, new, 1)
    for old, new in (
        (STREAM_OLD, STREAM_NEW),
        ('"stream-rx drop#%lu remaining=%lu",\n\t\t\t\t         (unsigned long)sdio_rx_stream_drops);',
         '"stream-rx drop#%lu remaining=%lu",\n\t\t\t\t         (unsigned long)sdio_rx_stream_drops, (unsigned long)buf_len);'),
        ('"Failed to push data to rx queue"', '"SDIO RX transfer processing failed"'),
        ('ESP_LOGW(TAG, "dma_alloc(%lu) failed; dropping read",',
         'ESP_LOGD(TAG, "dma_alloc(%lu) unavailable; retry handled by reader",'),
        ('"mempool OOM start (TX)"', '"TX DMA allocation failed; dropping frame without host reset"'),
    ):
        if text.count(new) == 1:
            continue
        if text.count(old) != 1:
            raise RuntimeError('ESP-Hosted SDIO source changed; review allocation diagnostics')
        text = text.replace(old, new, 1)
    if 'buffer unavailable after retries; restarting host' in text:
        raise RuntimeError('Obsolete SDIO OOM reboot path remains')
    return text


def patch(root):
    source = Path(root) / SOURCE
    original = source.read_text()
    text = patched(original)
    if text != original:
        source.write_text(text)
        print('[Host SDIO] Applied allocation recovery without OOM host reset (v2)')


if __name__ == '__main__':
    import sys
    patch(sys.argv[1])

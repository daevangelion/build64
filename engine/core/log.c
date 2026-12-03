/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Ported from MIT ac3n64 04134cc (original mechanism hl64 bd96926). */
#include "engine/core/fmt.h"

#include "b64/limits.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"

#define RING_MASK	(B64_LOG_RING_BYTES - 1u)

typedef char ring_size_is_pow2[(B64_LOG_RING_BYTES & RING_MASK) == 0 ? 1 : -1];

/* Per-frame statistics (log_frame_printf) yield to every other line: one is
 * kept only while the pending lines with it fill at most a quarter of the
 * ring, so any other line is pushed out of the ring only when more than
 * three quarters of a ring of lines that are not frame lines follow it
 * before a flush (by a ring of any lines, before). The next flush counts
 * the frame lines not kept:
 * `log: D bytes dropped, S frame lines suppressed` before the pending
 * lines. */
#define FRAME_ROOM	(B64_LOG_RING_BYTES / 4u)

static char	ring[B64_LOG_RING_BYTES];
static uint32_t	head, flushed, dropped;
static uint32_t peak_pending;
static uint64_t dropped_total;
/* In .data, ahead of the pinned hot data (plat/n64/hot.ld): a variable in
 * .sbss would move every .sbss object after it. */
static uint32_t	suppressed __attribute__((section(".data.log_suppressed")));

/* A line, kept if the pending bytes stay within `limit` with it. */
static void emit(uint32_t limit, const char *fmt, va_list ap)
{
	char line[B64_LOG_LINE_MAX];
	int n = b64_vsnprintf(line, sizeof(line), fmt, ap);
	int i;

	if (n < 0)
		sys_error("invalid log format: %s",fmt);
	if (n >= (int)sizeof(line))
		n = (int)sizeof(line) - 1;
	if (head - flushed + (uint32_t)n > limit)
	{
		suppressed++;
		return;
	}
	for (i = 0; i < n; i++)
		ring[head++ & RING_MASK] = line[i];
	if(head-flushed>peak_pending)peak_pending=head-flushed;
	if (head - flushed > B64_LOG_RING_BYTES)
	{
		dropped += head - flushed - B64_LOG_RING_BYTES;
		dropped_total += head - flushed - B64_LOG_RING_BYTES;
		flushed = head - B64_LOG_RING_BYTES;
	}
}

void log_vprintf(const char *fmt, va_list ap)
{
	emit(~0u, fmt, ap);
}

void log_printf(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	emit(~0u, fmt, ap);
	va_end(ap);
}

void log_frame_printf(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	emit(FRAME_ROOM, fmt, ap);
	va_end(ap);
}

void log_flush(void)
{
	if (dropped || suppressed)
	{
		char msg[80];
		int n = b64_snprintf(msg, sizeof(msg), "log: %lu bytes dropped, %lu frame lines suppressed\n",
			(unsigned long)dropped, (unsigned long)suppressed);

		dropped = suppressed = 0;
		sys_log_write(msg, (uint32_t)n);
	}
	while (flushed != head)
	{
		uint32_t at = flushed & RING_MASK;
		uint32_t n = head - flushed;

		if (n > B64_LOG_RING_BYTES - at)
			n = B64_LOG_RING_BYTES - at;
		sys_log_write(ring + at, n);
		flushed += n;
	}
}

void log_stats(log_stats_t *out)
{
	out->peak_pending=peak_pending;
	out->dropped=dropped_total;
	out->suppressed=suppressed;
}

void log_report(void)
{
	char line[112];
	int n=b64_snprintf(line,sizeof(line),
		"log-ring: bytes=%u peak_pending=%lu dropped=%llu\n",
		B64_LOG_RING_BYTES,(unsigned long)peak_pending,(unsigned long long)dropped_total);
	if(n<0 || n>=(int)sizeof(line))sys_error("log stats formatting");
	sys_log_write(line,(uint32_t)n);
}

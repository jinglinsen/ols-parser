#include "ols.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *slurp(const char *path, size_t *out_len)
{
	FILE *f;
	long n;
	void *buf;

	f = fopen(path, "rb");
	if (!f)
		return NULL;
	if (fseek(f, 0, SEEK_END) < 0 || (n = ftell(f)) < 0) {
		fclose(f);
		return NULL;
	}
	rewind(f);
	buf = malloc((size_t)n);
	if (!buf) { fclose(f); return NULL; }
	if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
		free(buf); fclose(f); return NULL;
	}
	fclose(f);
	*out_len = (size_t)n;
	return buf;
}

static const char *nz(const char *s)
{
	return (s && s[0]) ? s : "-";
}

static void kv(const char *k, const char *v)
{
	printf("  %-22s %s\n", k, nz(v));
}

static void kv_u(const char *k, uint64_t v)
{
	printf("  %-22s %" PRIu64 "\n", k, v);
}

static void kv_h(const char *k, uint64_t v)
{
	printf("  %-22s 0x%" PRIx64 "\n", k, v);
}

static void dump_metadata(const struct ols_metadata *m)
{
	printf("── METADATA ──\n");
	kv("Make",                 m->make);
	kv("Model",                m->model);
	kv("Type",                 m->type);
	kv("Year",                 m->year);
	kv("Output",               m->output);
	kv("Cylinders",            m->cylinders);
	kv("Country",              m->country);
	kv("Drivetrain",           m->drivetrain);
	kv("Memory",               m->memory);
	kv("Manufacturer",         m->manufacturer);
	kv("ECU Name",             m->ecu_name);
	kv("HW Number",            m->hw_number);
	kv("SW Number",            m->sw_number);
	kv("Production No",        m->production_no);
	kv("Engine Code",          m->engine_code);
	kv("Transmission",         m->transmission);
	kv("Last Write (FILETIME)", "");
	printf("    0x%016" PRIx64 "\n", m->last_write_time);
	kv("Original File Name",   m->original_file_name);
	kv("WinOLS Version",       m->winols_version_string);
	kv("Revision Tag",         m->revision_tag);
	kv("Base Address (hex)",   m->base_address_hex);
	if (m->build_number_set)     kv_u("Build Number",       m->build_number);
	if (m->checksum_set)         kv_h("Checksum",           m->checksum);
	if (m->flags_set)            kv_h("Flags",              m->flags);
	if (m->import_comment[0])    kv("Import Comment",       m->import_comment);
	if (m->post_comment_flag_set)kv_u("Post Comment Flag",  m->post_comment_flag);
	if (m->tag[0])               kv("Tag",                  m->tag);
	if (m->region_count_set)     kv_u("Region Count",       m->region_count);
	if (m->notes[0])             kv("Notes",                m->notes);
	printf("\n");
}

static void dump_axis(const struct ols_axis *a, const char *label)
{
	if (!a->has_pts_address && !a->has_scaling && a->pts_count <= 0)
		return;
	printf("    %s axis: ", label);
	if (a->has_pts_address)
		printf("addr=0x%08x ", a->pts_address);
	if (a->has_scaling)
		printf("scale=%g offset=%g ", a->scale, a->offset);
	printf("dt=%u %db %s %s pts=%d",
	       a->pts_data_type, a->pts_data_size,
	       a->pts_signed ? "signed" : "unsigned",
	       a->pts_big_endian ? "BE" : "LE",
	       a->pts_count);
	if (a->input_name[0])
		printf(" input=%s", a->input_name);
	if (a->unit[0])
		printf(" [%s]", a->unit);
	printf("\n");
	if (a->npts_values > 0 && a->npts_values <= 16) {
		printf("      values: ");
		for (size_t i = 0; i < a->npts_values; i++)
			printf("%s%g", i ? ", " : "", a->pts_values[i]);
		printf("\n");
	} else if (a->npts_values > 16) {
		printf("      values: ");
		for (size_t i = 0; i < 8; i++)
			printf("%s%g", i ? ", " : "", a->pts_values[i]);
		printf(" ... (%zu total)\n", a->npts_values);
	}
}

static void dump_versions(const struct ols_ctx *c)
{
	printf("── VERSIONS (%zu) ──\n", c->nversions);
	for (size_t i = 0; i < c->nversions; i++) {
		const struct ols_version *v = &c->versions[i];
		printf("  [%d] %-16s  rom=%zu bytes  base=0x%08x  segs=%zu\n",
		       v->index, v->name, v->rom_size,
		       v->base_address, v->nsegments);
		for (size_t j = 0; j < v->nsegments; j++) {
			const struct ols_segment *s = &v->segments[j];
			printf("      seg[%zu] flash=0x%08x+0x%08x file=0x%zx  hash=0x%08x  framing=%u  %s",
			       j, s->flash_base, s->flash_size,
			       s->data_start, s->hash, s->framing_bytes,
			       s->is_primary ? "primary" : "nested");
			if (s->proj_tag[0])
				printf("  tag='%s'", s->proj_tag);
			printf("\n");
		}
	}
	printf("\n");
}

static void dump_maps(const struct ols_ctx *c, int verbose)
{
	printf("── MAPS (%zu) ──\n", c->nmaps);
	for (size_t i = 0; i < c->nmaps; i++) {
		const struct ols_map *m = &c->maps[i];
		printf("[%5zu] %-5s %3dx%-3d @%08x  %s\n",
		       i, m->type, m->nx, m->ny, m->raw_address, m->name);
		if (!verbose)
			continue;
		if (m->description[0] && strcmp(m->description, m->name) != 0)
			printf("    desc    : %s\n", m->description);
		printf("    cell    : %d byte%s %s %s  dt=%u  %s\n",
		       m->data_size, m->data_size == 1 ? "" : "s",
		       m->data_signed ? "signed" : "unsigned",
		       m->cell_big_endian ? "BE" : "LE",
		       m->cell_data_type,
		       m->column_major ? "col-major" : "row-major");
		if (m->has_scaling)
			printf("    scale   : y = %g * raw + %g%s%s\n",
			       m->scale, m->offset,
			       m->unit[0] ? "  [" : "",
			       m->unit[0] ? m->unit : "");
		if (m->rom_end > m->raw_address)
			printf("    extent  : 0x%08x..0x%08x (%u bytes)\n",
			       m->raw_address, m->rom_end,
			       m->rom_end - m->raw_address);
		dump_axis(&m->x_axis, "X");
		if (m->has_y_axis)
			dump_axis(&m->y_axis, "Y");
	}
	printf("\n");
}

static int usage(const char *a)
{
	fprintf(stderr, "usage: %s [-v] [-q] <file.ols>\n"
	                "  -v  dump full per-map metadata (cell, scaling, axes)\n"
	                "  -q  omit per-map listing (header + metadata only)\n", a);
	return 2;
}

int main(int argc, char **argv)
{
	struct ols_ctx ctx;
	size_t len;
	void *data;
	const char *path = NULL;
	int verbose = 0, quiet = 0;

	for (int i = 1; i < argc; i++) {
		const char *s = argv[i];
		if (s[0] == '-' && s[1]) {
			for (int j = 1; s[j]; j++) {
				switch (s[j]) {
				case 'v': verbose = 1; break;
				case 'q': quiet = 1; break;
				default:  return usage(argv[0]);
				}
			}
		} else {
			path = s;
		}
	}
	if (!path)
		return usage(argv[0]);

	data = slurp(path, &len);
	if (!data) {
		perror(path);
		return 1;
	}

	if (ols_parse(data, len, &ctx) < 0) {
		fprintf(stderr, "ols_parse: %s\n", ctx.err);
		free(data);
		return 1;
	}

	printf("── HEADER ──\n");
	printf("  file_size       %zu bytes\n", len);
	printf("  magic           0x%08x\n", ctx.header.magic);
	printf("  format_version  %u\n", ctx.header.format_version);
	printf("  declared_size   %u\n", ctx.header.declared_size);
	printf("  anchors         M1=%lld M2=%lld M3=%lld M4=%lld M5=%lld M6=%lld M7=%lld\n",
	       (long long)ctx.anchors[0], (long long)ctx.anchors[1],
	       (long long)ctx.anchors[2], (long long)ctx.anchors[3],
	       (long long)ctx.anchors[4], (long long)ctx.anchors[5],
	       (long long)ctx.anchors[6]);
	printf("\n");

	dump_metadata(&ctx.metadata);
	dump_versions(&ctx);
	if (!quiet)
		dump_maps(&ctx, verbose);

	if (ctx.nwarnings) {
		printf("── WARNINGS (%zu) ──\n", ctx.nwarnings);
		for (size_t i = 0; i < ctx.nwarnings; i++)
			printf("  %s\n", ctx.warnings[i]);
	}

	ols_free(&ctx);
	free(data);
	return 0;
}

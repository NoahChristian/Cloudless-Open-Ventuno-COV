/*
 * qnnbench: a synthetic network, built at run time through the Qualcomm AI
 * Engine Direct (QNN) C API, run on the neural processing unit (NPU) and
 * on the central processing unit (CPU), timed, and the two outputs compared.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * No model file and no converter: fixed-seed weights and a fixed-seed
 * synthetic dataset. Builds against Qualcomm's `qairt-headers`, which
 * this repository does not carry.
 *
 *   qnnbench [--net mlp|conv] [--backends htp,cpu] [--iters N] [--samples S]
 *            [--batch B] [--width K] [--layers L] [--hw H] [--channels C]
 *            [--perf svs|nom|turbo|max] [--dtype fp16|int8]
 *            [--hold SECONDS [--window SECONDS]]
 *
 * See docs/notes/bench/npu.md for the networks, the precision and `match`.
 */
#define _GNU_SOURCE
#include <assert.h>   /* QnnHtpPerfInfrastructure.h uses static_assert */
#include <dlfcn.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>   /* QnnHtpGraph.h uses bool without including it */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "QnnInterface.h"
#include "QnnTypes.h"
#include "QnnOpDef.h"
#include "HTP/QnnHtpGraph.h"
#include "HTP/QnnHtpDevice.h"
#include "HTP/QnnHtpPerfInfrastructure.h"

#include "../power.h"

#define MAXL 64

struct opts {
	const char *net, *perf;
	char backends[64];
	int iters, samples, batch, width, layers, hw, channels, verbose;
	int int8;               /* --dtype int8: the NPU's graph in 8-bit integers */
	double hold, window;    /* --hold S, --window W: back to back, with power */
};

/* 8-bit ranges, fixed rather than calibrated: the inputs are uniform in
 * [-1, 1], and with the weights scaled as below every layer's outputs stay
 * within ACT_RANGE, as the float runs show (largest output 4.24). */
#define ACT_RANGE 6.0f

/* float = (q + offset) * scale, as QnnTypes.h defines it. */
struct qparam {
	float scale;
	int32_t offset;
};

static uint8_t quant_u8(float x, struct qparam p)
{
	float q = roundf(x / p.scale) - (float)p.offset;

	return (uint8_t)(q < 0.0f ? 0.0f : q > 255.0f ? 255.0f : q);
}

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* A fixed-seed generator, so every run and every backend sees the same
 * weights and the same synthetic dataset. */
static uint64_t rng = 0x9E3779B97F4A7C15ull;

static float urand(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return (float)((rng >> 40) * (1.0 / 16777216.0)) * 2.0f - 1.0f;
}

static void logcb(const char *fmt, QnnLog_Level_t level, uint64_t ts, va_list ap)
{
	(void)ts;
	fprintf(stderr, "qnn[%d]: ", (int)level);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
}

static int cmp_d(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;

	return x < y ? -1 : x > y;
}

#define CHECK(call, what)                                                        \
	do {                                                                   \
		Qnn_ErrorHandle_t e_ = (call);                                 \
		if (QNN_GET_ERROR_CODE(e_) != QNN_SUCCESS) {                   \
			fprintf(stderr, "qnnbench: %s: %s failed, error %lu\n", \
				be->name, what, (unsigned long)QNN_GET_ERROR_CODE(e_)); \
			return -1;                                             \
		}                                                              \
	} while (0)

struct tensor {
	Qnn_Tensor_t t;
	uint32_t dims[4];
	char name[32];
};

struct backend {
	const char *name, *lib;
	int htp;
	QNN_INTERFACE_VER_TYPE q;
	Qnn_LogHandle_t log;
	Qnn_BackendHandle_t backend;
	Qnn_DeviceHandle_t device;
	Qnn_ContextHandle_t ctx;
	Qnn_GraphHandle_t graph;
	struct tensor in, out;
	double finalize_ms;
	QnnHtpDevice_PerfInfrastructure_t *perf;
	uint32_t power_id;
};

/* The voltage corners --perf names, for the HTP core and its bus alike. */
static const struct {
	const char *name;
	QnnHtpPerfInfrastructure_VoltageCorner_t corner;
} corners[] = {
	{ "svs", DCVS_VOLTAGE_VCORNER_SVS },
	{ "nom", DCVS_VOLTAGE_VCORNER_NOM },
	{ "turbo", DCVS_VOLTAGE_VCORNER_TURBO },
	{ "max", DCVS_VOLTAGE_VCORNER_MAX_VOLTAGE_CORNER },
};

/* A vote through the HTP's performance interface: automatic scaling off,
 * performance mode, sleep off, and the core's and bus's voltage corners
 * pinned at the one named, with the call path's polling on. Without
 * --perf no vote is made and the runtime's default policy applies. */
static int vote(struct backend *be, const char *perf)
{
	QnnDevice_Infrastructure_t infra = NULL;
	QnnHtpPerfInfrastructure_PowerConfig_t dcvs, lat, poll;
	const QnnHtpPerfInfrastructure_PowerConfig_t *cfg[4] = { &dcvs, &lat, &poll, NULL };
	QnnHtpPerfInfrastructure_VoltageCorner_t c = DCVS_VOLTAGE_VCORNER_UNKNOWN;

	for (size_t i = 0; i < sizeof(corners) / sizeof(corners[0]); i++)
		if (!strcmp(perf, corners[i].name))
			c = corners[i].corner;
	if (c == DCVS_VOLTAGE_VCORNER_UNKNOWN) {
		fprintf(stderr, "qnnbench: --perf %s: not one of svs, nom, turbo, max\n", perf);
		return -1;
	}
	CHECK(be->q.deviceGetInfrastructure(&infra), "deviceGetInfrastructure");
	if (((QnnHtpDevice_Infrastructure_t *)infra)->infraType != QNN_HTP_DEVICE_INFRASTRUCTURE_TYPE_PERF) {
		fprintf(stderr, "qnnbench: %s: no performance interface\n", be->name);
		return -1;
	}
	be->perf = &((QnnHtpDevice_Infrastructure_t *)infra)->perfInfra;
	CHECK(be->perf->createPowerConfigId(0, 0, &be->power_id), "createPowerConfigId");

	memset(&dcvs, 0, sizeof(dcvs));
	dcvs.option = QNN_HTP_PERF_INFRASTRUCTURE_POWER_CONFIGOPTION_DCVS_V3;
	dcvs.dcvsV3Config.contextId = be->power_id;
	dcvs.dcvsV3Config.setDcvsEnable = 1;
	dcvs.dcvsV3Config.dcvsEnable = 0;
	dcvs.dcvsV3Config.powerMode = QNN_HTP_PERF_INFRASTRUCTURE_POWERMODE_PERFORMANCE_MODE;
	dcvs.dcvsV3Config.setSleepLatency = 1;
	dcvs.dcvsV3Config.sleepLatency = 40;
	dcvs.dcvsV3Config.setSleepDisable = 1;
	dcvs.dcvsV3Config.sleepDisable = 1;
	dcvs.dcvsV3Config.setBusParams = 1;
	dcvs.dcvsV3Config.busVoltageCornerMin = c;
	dcvs.dcvsV3Config.busVoltageCornerTarget = c;
	dcvs.dcvsV3Config.busVoltageCornerMax = c;
	dcvs.dcvsV3Config.setCoreParams = 1;
	dcvs.dcvsV3Config.coreVoltageCornerMin = c;
	dcvs.dcvsV3Config.coreVoltageCornerTarget = c;
	dcvs.dcvsV3Config.coreVoltageCornerMax = c;
	memset(&lat, 0, sizeof(lat));
	lat.option = QNN_HTP_PERF_INFRASTRUCTURE_POWER_CONFIGOPTION_RPC_CONTROL_LATENCY;
	lat.rpcControlLatencyConfig = 100;
	memset(&poll, 0, sizeof(poll));
	poll.option = QNN_HTP_PERF_INFRASTRUCTURE_POWER_CONFIGOPTION_RPC_POLLING_TIME;
	poll.rpcPollingTimeConfig = QNN_HTP_PERF_INFRASTRUCTURE_POWER_CONFIG_MAX_RPC_POLLING_TIME;
	CHECK(be->perf->setPowerConfig(be->power_id, cfg), "setPowerConfig");
	printf("vote %s corner=%s dcvs=off mode=performance sleep=off rpc_polling_us=%u\n",
	       be->name, perf, QNN_HTP_PERF_INFRASTRUCTURE_POWER_CONFIG_MAX_RPC_POLLING_TIME);
	return 0;
}

/* The network's description, shared by both backends. */
static struct {
	int conv, layers;
	uint32_t in_dims[4], out_dims[4], rank;
	size_t in_n, out_n;
	float *w[MAXL], *b[MAXL];
	uint32_t w_dims[4], b_dims[1], w_rank;
	size_t w_n, b_n;
	double flops;
	/* --dtype int8 only: the weights and biases as the NPU's graph holds
	 * them, and each tensor's scale and offset. */
	uint8_t *wq[MAXL];
	int32_t *bq[MAXL];
	struct qparam in_q, w_q[MAXL], pre_q, act_q;
} net;

static void tensor_quant(struct tensor *t, Qnn_DataType_t type, struct qparam p);

static void tensor_init(struct tensor *t, const char *name, Qnn_TensorType_t type,
			uint32_t rank, const uint32_t *dims, void *data, size_t bytes)
{
	Qnn_Tensor_t z = QNN_TENSOR_INIT;

	t->t = z;
	snprintf(t->name, sizeof(t->name), "%s", name);
	memcpy(t->dims, dims, rank * sizeof(uint32_t));
	t->t.v1.name = t->name;
	t->t.v1.type = type;
	t->t.v1.dataFormat = QNN_TENSOR_DATA_FORMAT_DENSE;
	t->t.v1.dataType = QNN_DATATYPE_FLOAT_32;
	t->t.v1.rank = rank;
	t->t.v1.dimensions = t->dims;
	t->t.v1.memType = QNN_TENSORMEMTYPE_RAW;
	t->t.v1.clientBuf.data = data;
	t->t.v1.clientBuf.dataSize = (uint32_t)bytes;
}

static void tensor_quant(struct tensor *t, Qnn_DataType_t type, struct qparam p)
{
	t->t.v1.dataType = type;
	t->t.v1.quantizeParams.encodingDefinition = QNN_DEFINITION_DEFINED;
	t->t.v1.quantizeParams.quantizationEncoding = QNN_QUANTIZATION_ENCODING_SCALE_OFFSET;
	t->t.v1.quantizeParams.scaleOffsetEncoding.scale = p.scale;
	t->t.v1.quantizeParams.scaleOffsetEncoding.offset = p.offset;
}

static int make_tensor(struct backend *be, struct tensor *t)
{
	CHECK(be->q.tensorCreateGraphTensor(be->graph, &t->t), t->name);
	return 0;
}

/* Whether this backend runs the 8-bit graph: the NPU's, under --dtype int8. */
static int q8;

static int build(struct backend *be)
{
	static uint32_t stride[2] = { 1, 1 }, pad[4] = { 1, 1, 1, 1 };
	static uint32_t stride_dims[1] = { 2 }, pad_dims[2] = { 2, 2 };
	QnnHtpGraph_CustomConfig_t hc = QNN_HTP_GRAPH_CUSTOM_CONFIG_INIT;
	QnnGraph_Config_t gc = QNN_GRAPH_CONFIG_INIT;
	const QnnGraph_Config_t *gcs[2] = { NULL, NULL };
	struct tensor cur, nxt, w, b, act;
	char nm[32], nm2[32];
	double t0;

	if (be->htp && !q8) {
		hc.option = QNN_HTP_GRAPH_CONFIG_OPTION_PRECISION;
		hc.precision = QNN_PRECISION_FLOAT16;
		gc.option = QNN_GRAPH_CONFIG_OPTION_CUSTOM;
		gc.customConfig = &hc;
		gcs[0] = &gc;
	}
	CHECK(be->q.graphCreate(be->ctx, "bench", gcs[0] ? gcs : NULL, &be->graph), "graphCreate");

	tensor_init(&be->in, "in", QNN_TENSOR_TYPE_APP_WRITE, net.rank, net.in_dims, NULL, 0);
	if (q8)
		tensor_quant(&be->in, QNN_DATATYPE_UFIXED_POINT_8, net.in_q);
	if (make_tensor(be, &be->in))
		return -1;
	cur = be->in;
	for (int l = 0; l < net.layers; l++) {
		int last = l == net.layers - 1;
		Qnn_Tensor_t ins[3];
		Qnn_Param_t params[2];
		Qnn_OpConfig_t op = QNN_OPCONFIG_INIT;
		struct tensor st, pt;
		char opname[32];

		snprintf(nm, sizeof(nm), "w%d", l);
		snprintf(nm2, sizeof(nm2), "b%d", l);
		if (q8) {
			/* The bias in 32-bit, at the input's scale times the weights'. */
			struct qparam bp = { (l == 0 ? net.in_q.scale : net.act_q.scale) * net.w_q[l].scale, 0 };

			tensor_init(&w, nm, QNN_TENSOR_TYPE_STATIC, net.w_rank, net.w_dims,
				    net.wq[l], net.w_n);
			tensor_quant(&w, QNN_DATATYPE_UFIXED_POINT_8, net.w_q[l]);
			tensor_init(&b, nm2, QNN_TENSOR_TYPE_STATIC, 1, net.b_dims,
				    net.bq[l], net.b_n * sizeof(int32_t));
			tensor_quant(&b, QNN_DATATYPE_SFIXED_POINT_32, bp);
		} else {
			tensor_init(&w, nm, QNN_TENSOR_TYPE_STATIC, net.w_rank, net.w_dims,
				    net.w[l], net.w_n * sizeof(float));
			tensor_init(&b, nm2, QNN_TENSOR_TYPE_STATIC, 1, net.b_dims,
				    net.b[l], net.b_n * sizeof(float));
		}
		snprintf(nm, sizeof(nm), "mm%d", l);
		tensor_init(&nxt, nm, QNN_TENSOR_TYPE_NATIVE, net.rank, net.out_dims, NULL, 0);
		if (q8)
			tensor_quant(&nxt, QNN_DATATYPE_UFIXED_POINT_8, net.pre_q);
		if (make_tensor(be, &w) || make_tensor(be, &b) || make_tensor(be, &nxt))
			return -1;
		ins[0] = cur.t;
		ins[1] = w.t;
		ins[2] = b.t;
		snprintf(opname, sizeof(opname), "op%d", l);
		op.v1.name = opname;
		op.v1.packageName = QNN_OP_PACKAGE_NAME_QTI_AISW;
		op.v1.numOfInputs = 3;
		op.v1.inputTensors = ins;
		op.v1.numOfOutputs = 1;
		op.v1.outputTensors = &nxt.t;
		if (net.conv) {
			Qnn_Param_t z = QNN_PARAM_INIT;

			snprintf(nm, sizeof(nm), "s%d", l);
			tensor_init(&st, nm, QNN_TENSOR_TYPE_STATIC, 1, stride_dims, stride, sizeof(stride));
			st.t.v1.dataType = QNN_DATATYPE_UINT_32;
			snprintf(nm, sizeof(nm), "p%d", l);
			tensor_init(&pt, nm, QNN_TENSOR_TYPE_STATIC, 2, pad_dims, pad, sizeof(pad));
			pt.t.v1.dataType = QNN_DATATYPE_UINT_32;
			if (make_tensor(be, &st) || make_tensor(be, &pt))
				return -1;
			params[0] = z;
			params[0].paramType = QNN_PARAMTYPE_TENSOR;
			params[0].name = QNN_OP_CONV_2D_PARAM_STRIDE;
			params[0].tensorParam = st.t;
			params[1] = z;
			params[1].paramType = QNN_PARAMTYPE_TENSOR;
			params[1].name = QNN_OP_CONV_2D_PARAM_PAD_AMOUNT;
			params[1].tensorParam = pt.t;
			op.v1.typeName = QNN_OP_CONV_2D;
			op.v1.numOfParams = 2;
			op.v1.params = params;
		} else {
			op.v1.typeName = QNN_OP_FULLY_CONNECTED;
		}
		CHECK(be->q.graphAddNode(be->graph, op), opname);

		/* The ReLU; the last one writes the graph's output. */
		if (last) {
			tensor_init(&be->out, "out", QNN_TENSOR_TYPE_APP_READ, net.rank, net.out_dims, NULL, 0);
			if (q8)
				tensor_quant(&be->out, QNN_DATATYPE_UFIXED_POINT_8, net.act_q);
			if (make_tensor(be, &be->out))
				return -1;
			act = be->out;
		} else {
			snprintf(nm, sizeof(nm), "act%d", l);
			tensor_init(&act, nm, QNN_TENSOR_TYPE_NATIVE, net.rank, net.out_dims, NULL, 0);
			if (q8)
				tensor_quant(&act, QNN_DATATYPE_UFIXED_POINT_8, net.act_q);
			if (make_tensor(be, &act))
				return -1;
		}
		{
			Qnn_OpConfig_t r = QNN_OPCONFIG_INIT;

			snprintf(opname, sizeof(opname), "relu%d", l);
			r.v1.name = opname;
			r.v1.packageName = QNN_OP_PACKAGE_NAME_QTI_AISW;
			r.v1.typeName = QNN_OP_RELU;
			r.v1.numOfInputs = 1;
			r.v1.inputTensors = &nxt.t;
			r.v1.numOfOutputs = 1;
			r.v1.outputTensors = &act.t;
			CHECK(be->q.graphAddNode(be->graph, r), opname);
		}
		cur = act;
	}
	t0 = now_ms();
	CHECK(be->q.graphFinalize(be->graph, NULL, NULL), "graphFinalize");
	be->finalize_ms = now_ms() - t0;
	return 0;
}

static int open_backend(struct backend *be, int verbose)
{
	typedef Qnn_ErrorHandle_t (*getp_t)(const QnnInterface_t ***, uint32_t *);
	const QnnInterface_t **prov = NULL;
	uint32_t n = 0;
	void *h = dlopen(be->lib, RTLD_NOW | RTLD_LOCAL);
	getp_t getp;

	if (h == NULL) {
		fprintf(stderr, "qnnbench: %s: %s\n", be->name, dlerror());
		return -1;
	}
	getp = (getp_t)dlsym(h, "QnnInterface_getProviders");
	if (getp == NULL || getp(&prov, &n) != QNN_SUCCESS || n == 0) {
		fprintf(stderr, "qnnbench: %s: no interface provider in %s\n", be->name, be->lib);
		return -1;
	}
	if (prov[0]->apiVersion.coreApiVersion.major != QNN_API_VERSION_MAJOR ||
	    prov[0]->apiVersion.coreApiVersion.minor < QNN_API_VERSION_MINOR) {
		fprintf(stderr, "qnnbench: %s: core API %u.%u, built for %u.%u\n", be->name,
			prov[0]->apiVersion.coreApiVersion.major,
			prov[0]->apiVersion.coreApiVersion.minor,
			QNN_API_VERSION_MAJOR, QNN_API_VERSION_MINOR);
		return -1;
	}
	be->q = prov[0]->QNN_INTERFACE_VER_NAME;
	printf("backend %s lib=%s provider=%s core_api=%u.%u.%u backend_api=%u.%u.%u\n",
	       be->name, be->lib, prov[0]->providerName ? prov[0]->providerName : "-",
	       prov[0]->apiVersion.coreApiVersion.major, prov[0]->apiVersion.coreApiVersion.minor,
	       prov[0]->apiVersion.coreApiVersion.patch, prov[0]->apiVersion.backendApiVersion.major,
	       prov[0]->apiVersion.backendApiVersion.minor, prov[0]->apiVersion.backendApiVersion.patch);
	if (be->q.logCreate != NULL)
		be->q.logCreate(logcb, verbose ? QNN_LOG_LEVEL_INFO : QNN_LOG_LEVEL_WARN, &be->log);
	CHECK(be->q.backendCreate(be->log, NULL, &be->backend), "backendCreate");
	be->device = NULL;
	if (be->q.deviceCreate != NULL &&
	    QNN_GET_ERROR_CODE(be->q.deviceCreate(be->log, NULL, &be->device)) != QNN_SUCCESS)
		be->device = NULL;   /* a backend with no device API runs without one */
	CHECK(be->q.contextCreate(be->backend, be->device, NULL, &be->ctx), "contextCreate");
	return 0;
}

/* The hottest of the kernel's thermal zones, in degrees C, and its name. */
static double hottest(char *type, size_t typelen)
{
	double best = -273.0;

	snprintf(type, typelen, "-");
	for (int z = 0; z < 256; z++) {
		char p[96], ty[64] = "";
		long mc;
		FILE *f;

		snprintf(p, sizeof(p), "/sys/class/thermal/thermal_zone%d/temp", z);
		f = fopen(p, "r");
		if (f == NULL)
			break;
		if (fscanf(f, "%ld", &mc) != 1)
			mc = -273000;
		fclose(f);
		snprintf(p, sizeof(p), "/sys/class/thermal/thermal_zone%d/type", z);
		f = fopen(p, "r");
		if (f != NULL) {
			if (fgets(ty, sizeof(ty), f) != NULL)
				ty[strcspn(ty, "\n")] = '\0';
			fclose(f);
		}
		if (mc / 1000.0 > best) {
			best = mc / 1000.0;
			snprintf(type, typelen, "%s", ty);
		}
	}
	return best;
}

static double idle_w = -1.0;   /* --hold's baseline, taken once at the start */

static int run(struct backend *be, const struct opts *o, void **inputs, size_t in_bytes,
	       void **outputs, size_t out_bytes)
{
	double *t = calloc((size_t)o->iters, sizeof(double));
	double first = 0, sum = 0;
	int k = 0;

	if (t == NULL)
		return -1;
	be->in.t.v1.clientBuf.dataSize = (uint32_t)in_bytes;
	be->out.t.v1.clientBuf.dataSize = (uint32_t)out_bytes;
	/* One pass over the dataset, kept for the comparison; the first call
	 * is timed apart, since it carries one-time setup. */
	for (int s = 0; s < o->samples; s++) {
		double t0 = now_ms();

		be->in.t.v1.clientBuf.data = inputs[s];
		be->out.t.v1.clientBuf.data = outputs[s];
		CHECK(be->q.graphExecute(be->graph, &be->in.t, 1, &be->out.t, 1, NULL, NULL), "graphExecute");
		if (s == 0)
			first = now_ms() - t0;
	}
	for (int i = 0; i < o->iters; i++) {
		double t0;

		be->in.t.v1.clientBuf.data = inputs[i % o->samples];
		be->out.t.v1.clientBuf.data = outputs[o->samples];   /* a scratch buffer */
		t0 = now_ms();
		CHECK(be->q.graphExecute(be->graph, &be->in.t, 1, &be->out.t, 1, NULL, NULL), "graphExecute");
		t[k++] = now_ms() - t0;
		sum += t[k - 1];
	}
	qsort(t, (size_t)k, sizeof(double), cmp_d);
	printf("%s %s dtype=%s finalize_ms=%.1f first_ms=%.3f iters=%d min_ms=%.3f median_ms=%.3f "
	       "p90_ms=%.3f max_ms=%.3f mean_ms=%.3f gflop=%.3f gflops_median=%.1f "
	       "inferences_per_s=%.1f\n",
	       be->name, o->net, q8 ? "int8" : be->htp ? "fp16" : "fp32", be->finalize_ms, first, k,
	       t[0], t[k / 2], t[(k * 9) / 10], t[k - 1], sum / k, net.flops / 1e9,
	       net.flops / 1e6 / t[k / 2], 1e3 / t[k / 2]);
	free(t);

	/* --hold: back to back for that long, board power read throughout, and
	 * each window's rate, power and hottest zone printed as it ends. */
	if (o->hold > 0) {
		struct power_mean all, win;
		double start = now_ms(), wstart = start, end = start + o->hold * 1e3;
		long n = 0, wn = 0;
		char ty[64];

		memset(&all, 0, sizeof(all));
		memset(&win, 0, sizeof(win));
		for (;;) {
			double now;

			be->in.t.v1.clientBuf.data = inputs[n % o->samples];
			CHECK(be->q.graphExecute(be->graph, &be->in.t, 1, &be->out.t, 1, NULL, NULL), "graphExecute");
			n++;
			wn++;
			power_sample(&all);
			power_sample(&win);
			now = now_ms();
			if (now - wstart >= o->window * 1e3 || now >= end) {
				double c = hottest(ty, sizeof(ty));

				printf("window %s t_s=%.0f inferences_per_s=%.1f gflops=%.1f board_w=%.2f "
				       "hottest_c=%.1f zone=%s\n", be->name, (now - start) / 1e3,
				       wn * 1e3 / (now - wstart), net.flops * wn / 1e6 / (now - wstart),
				       power_value(&win), c, ty);
				fflush(stdout);
				memset(&win, 0, sizeof(win));
				wstart = now;
				wn = 0;
			}
			if (now >= end)
				break;
		}
		{
			double secs = (now_ms() - start) / 1e3, rate = n / secs, busy = power_value(&all);
			double delta = busy - idle_w;

			printf("hold %s seconds=%.1f inferences=%ld inferences_per_s=%.1f gflops=%.1f "
			       "idle_w=%.2f busy_w=%.2f delta_w=%.2f mj_per_inference=%.3f "
			       "gflops_per_delta_w=%.1f power_readings=%u failed=%u\n",
			       be->name, secs, n, rate, net.flops * rate / 1e9, idle_w, busy, delta,
			       delta * 1e3 / rate, net.flops * rate / 1e9 / delta, all.n, all.failed);
		}
	}
	return 0;
}

/* Free in the reverse of creation, before the process exits: left to the
 * process's exit, the HTP backend logs an undefined mutex handle and
 * reports the graph as failed to destroy. */
static void close_backend(struct backend *be)
{
	if (be->perf != NULL)
		be->perf->destroyPowerConfigId(be->power_id);
	be->perf = NULL;
	if (be->ctx != NULL && be->q.contextFree != NULL)
		be->q.contextFree(be->ctx, NULL);
	if (be->device != NULL && be->q.deviceFree != NULL)
		be->q.deviceFree(be->device);
	if (be->backend != NULL && be->q.backendFree != NULL)
		be->q.backendFree(be->backend);
	if (be->log != NULL && be->q.logFree != NULL)
		be->q.logFree(be->log);
	be->ctx = NULL;
	be->device = NULL;
	be->backend = NULL;
	be->log = NULL;
}

static int usage(void)
{
	fprintf(stderr, "usage: qnnbench [--net mlp|conv] [--backends htp,cpu] [--iters N] "
		"[--samples S] [--batch B] [--width K] [--layers L] [--hw H] [--channels C]\n"
		"                [--perf svs|nom|turbo|max] [--dtype fp16|int8]\n"
		"                [--hold SECONDS [--window SECONDS]] [-v]\n");
	return 2;
}

int main(int argc, char **argv)
{
	struct opts o = { "mlp", NULL, "htp,cpu", 100, 8, 64, 1024, 8, 56, 64, 0, 0, 0.0, 10.0 };
	struct backend bes[2];
	float **out[2], **inputs;
	uint8_t **in8 = NULL, **out8 = NULL;
	int nb = 0;

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;

		if (!strcmp(a, "-v")) { o.verbose = 1; continue; }
		if (v == NULL)
			return usage();
		if (!strcmp(a, "--net")) o.net = v;
		else if (!strcmp(a, "--perf")) o.perf = v;
		else if (!strcmp(a, "--backends")) snprintf(o.backends, sizeof(o.backends), "%s", v);
		else if (!strcmp(a, "--iters")) o.iters = atoi(v);
		else if (!strcmp(a, "--samples")) o.samples = atoi(v);
		else if (!strcmp(a, "--batch")) o.batch = atoi(v);
		else if (!strcmp(a, "--width")) o.width = atoi(v);
		else if (!strcmp(a, "--layers")) o.layers = atoi(v);
		else if (!strcmp(a, "--hw")) o.hw = atoi(v);
		else if (!strcmp(a, "--channels")) o.channels = atoi(v);
		else if (!strcmp(a, "--dtype") && !strcmp(v, "int8")) o.int8 = 1;
		else if (!strcmp(a, "--dtype") && !strcmp(v, "fp16")) o.int8 = 0;
		else if (!strcmp(a, "--hold")) o.hold = atof(v);
		else if (!strcmp(a, "--window")) o.window = atof(v);
		else return usage();
		i++;
	}
	if (o.iters < 1 || o.samples < 1 || o.layers < 1 || o.layers > MAXL || o.hold < 0 ||
	    o.window <= 0 || (strcmp(o.net, "mlp") && strcmp(o.net, "conv")))
		return usage();
	if (o.hold > 0) {
		struct power_mean m;

		if (power_open() != 0) {
			fprintf(stderr, "qnnbench: --hold: no %s power monitor on this board\n", POWER_SENSOR);
			return 1;
		}
		idle_w = power_idle(5.0, &m);
		printf("idle board_w=%.2f readings=%u failed=%u seconds=5\n", idle_w, m.n, m.failed);
	}

	/* The network and its weights, He-scaled so activations keep their size
	 * through the ReLUs. */
	net.conv = !strcmp(o.net, "conv");
	net.layers = o.layers;
	if (net.conv) {
		uint32_t c = (uint32_t)o.channels, h = (uint32_t)o.hw;

		net.rank = 4;
		net.in_dims[0] = 1; net.in_dims[1] = h; net.in_dims[2] = h; net.in_dims[3] = c;
		memcpy(net.out_dims, net.in_dims, sizeof(net.in_dims));
		net.in_n = net.out_n = (size_t)h * h * c;
		net.w_rank = 4;
		net.w_dims[0] = 3; net.w_dims[1] = 3; net.w_dims[2] = c; net.w_dims[3] = c;
		net.w_n = 9u * c * c;
		net.b_dims[0] = c;
		net.b_n = c;
		net.flops = 2.0 * h * h * c * c * 9 * o.layers;
	} else {
		uint32_t bsz = (uint32_t)o.batch, k = (uint32_t)o.width;

		net.rank = 2;
		net.in_dims[0] = bsz; net.in_dims[1] = k;
		memcpy(net.out_dims, net.in_dims, sizeof(net.in_dims));
		net.in_n = net.out_n = (size_t)bsz * k;
		net.w_rank = 2;
		net.w_dims[0] = k; net.w_dims[1] = k;
		net.w_n = (size_t)k * k;
		net.b_dims[0] = k;
		net.b_n = k;
		net.flops = 2.0 * bsz * k * k * o.layers;
	}
	for (int l = 0; l < net.layers; l++) {
		size_t fan_in = net.conv ? 9u * (size_t)o.channels : (size_t)o.width;
		float s = sqrtf(6.0f / (float)fan_in);

		net.w[l] = malloc(net.w_n * sizeof(float));
		net.b[l] = malloc(net.b_n * sizeof(float));
		if (net.w[l] == NULL || net.b[l] == NULL)
			return 1;
		for (size_t i = 0; i < net.w_n; i++)
			net.w[l][i] = urand() * s;
		for (size_t i = 0; i < net.b_n; i++)
			net.b[l][i] = urand() * 0.01f;
	}
	inputs = malloc((size_t)o.samples * sizeof(float *));
	for (int s = 0; s < o.samples; s++) {
		inputs[s] = malloc(net.in_n * sizeof(float));
		for (size_t i = 0; i < net.in_n; i++)
			inputs[s][i] = urand();
	}
	/* --dtype int8: each tensor's range fixed as ACT_RANGE describes, the
	 * weights per tensor across their own largest value, unsigned with a
	 * midpoint offset; the biases in 32-bit at the scale their inputs give. */
	if (o.int8) {
		net.in_q = (struct qparam){ 2.0f / 255.0f, -128 };
		net.pre_q = (struct qparam){ 2.0f * ACT_RANGE / 255.0f, -128 };
		net.act_q = (struct qparam){ ACT_RANGE / 255.0f, 0 };
		for (int l = 0; l < net.layers; l++) {
			float m = 0.0f, bs;

			for (size_t i = 0; i < net.w_n; i++)
				m = fabsf(net.w[l][i]) > m ? fabsf(net.w[l][i]) : m;
			net.w_q[l] = (struct qparam){ 2.0f * m / 255.0f, -128 };
			net.wq[l] = malloc(net.w_n);
			net.bq[l] = malloc(net.b_n * sizeof(int32_t));
			if (net.wq[l] == NULL || net.bq[l] == NULL)
				return 1;
			for (size_t i = 0; i < net.w_n; i++)
				net.wq[l][i] = quant_u8(net.w[l][i], net.w_q[l]);
			bs = (l == 0 ? net.in_q.scale : net.act_q.scale) * net.w_q[l].scale;
			for (size_t i = 0; i < net.b_n; i++)
				net.bq[l][i] = (int32_t)lroundf(net.b[l][i] / bs);
		}
		in8 = malloc((size_t)o.samples * sizeof(uint8_t *));
		out8 = malloc((size_t)(o.samples + 1) * sizeof(uint8_t *));
		if (in8 == NULL || out8 == NULL)
			return 1;
		for (int s = 0; s < o.samples; s++) {
			in8[s] = malloc(net.in_n);
			if (in8[s] == NULL)
				return 1;
			for (size_t i = 0; i < net.in_n; i++)
				in8[s][i] = quant_u8(inputs[s][i], net.in_q);
		}
		for (int s = 0; s <= o.samples; s++)
			if ((out8[s] = calloc(net.out_n, 1)) == NULL)
				return 1;
	}

	printf("net %s layers=%d in=%ux%ux%ux%u gflop=%.3f samples=%d iters=%d\n", o.net,
	       o.layers, net.in_dims[0], net.in_dims[1], net.rank > 2 ? net.in_dims[2] : 1,
	       net.rank > 2 ? net.in_dims[3] : 1, net.flops / 1e9, o.samples, o.iters);

	for (char *tok = strtok(o.backends, ","); tok != NULL && nb < 2; tok = strtok(NULL, ",")) {
		struct backend *be = &bes[nb];

		memset(be, 0, sizeof(*be));
		if (!strcmp(tok, "htp")) {
			be->name = "htp";
			be->lib = "libQnnHtp.so";
			be->htp = 1;
		} else if (!strcmp(tok, "cpu")) {
			be->name = "cpu";
			be->lib = "libQnnCpu.so";
		} else {
			return usage();
		}
		out[nb] = malloc((size_t)(o.samples + 1) * sizeof(float *));
		for (int s = 0; s <= o.samples; s++)
			out[nb][s] = calloc(net.out_n, sizeof(float));
		q8 = o.int8 && be->htp;
		if (open_backend(be, o.verbose) || (be->htp && o.perf != NULL && vote(be, o.perf)) ||
		    build(be))
			return 1;
		if (q8 ? run(be, &o, (void **)in8, net.in_n, (void **)out8, net.out_n)
		       : run(be, &o, (void **)inputs, net.in_n * sizeof(float),
			     (void **)out[nb], net.out_n * sizeof(float)))
			return 1;
		if (q8)   /* back to floats, for the comparison */
			for (int s = 0; s < o.samples; s++)
				for (size_t i = 0; i < net.out_n; i++)
					out[nb][s][i] = ((float)out8[s][i] + (float)net.act_q.offset) * net.act_q.scale;
		close_backend(be);
		nb++;
	}
	if (nb == 2) {
		double maxdiff = 0, maxref = 0;
		size_t nonzero = 0;

		for (int s = 0; s < o.samples; s++)
			for (size_t i = 0; i < net.out_n; i++) {
				double d = fabs((double)out[0][s][i] - out[1][s][i]);
				double r = fabs((double)out[1][s][i]);

				maxdiff = d > maxdiff ? d : maxdiff;
				maxref = r > maxref ? r : maxref;
				nonzero += out[1][s][i] != 0.0f;
			}
		printf("match %s_vs_%s max_abs_diff=%.5g max_abs_ref=%.5g rel=%.3g "
		       "nonzero_ref=%zu of %zu\n", bes[0].name, bes[1].name, maxdiff, maxref,
		       maxref > 0 ? maxdiff / maxref : 0.0, nonzero, net.out_n * (size_t)o.samples);
	}
	return 0;
}

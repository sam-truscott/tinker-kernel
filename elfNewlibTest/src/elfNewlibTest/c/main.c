/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2016] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SERIES_TERMS 1000
#define NEWTON_ROUNDS 12
#define TEXT_SIZE 64u

static const char * series_test(void);
static const char * newton_test(void);
static const char * conversion_test(void);
static const char * special_values_test(void);
static const char * compare_test(void);
static const char * precision_test(void);
static const char * printf_test(void);
static const char * parse_test(void);
static const char * run_fp_tests(void);

static bool within(
	const double value,
	const double low,
	const double high)
{
	return value > low && value < high;
}

static bool within_float(
	const float value,
	const float low,
	const float high)
{
	return value > low && value < high;
}

static bool same(
	const double first,
	const double second)
{
	return first >= second && first <= second;
}

static void fill(unsigned char * const p, const size_t from, const size_t to, const unsigned char seed)
{
	for (size_t i = from; i < to; i++)
	{
		p[i] = (unsigned char)(seed + i);
	}
}

static bool intact(const unsigned char * const p, const size_t size, const unsigned char seed)
{
	for (size_t i = 0; i < size; i++)
	{
		if (p[i] != (unsigned char)(seed + i))
		{
			return false;
		}
	}
	return true;
}

/* realloc *p from old to size bytes, check what's kept survived and fill any new space */
static bool resize(unsigned char ** const p, const size_t old, const size_t size, const unsigned char seed)
{
	unsigned char * const q = realloc(*p, size);
	if (!q)
	{
		return false;
	}
	*p = q;
	const bool ok = intact(q, (size < old) ? size : old, seed);
	fill(q, old, size, seed);
	return ok;
}

static bool malloc_test(void)
{
	char * const first_break = sbrk(0);
	unsigned char * a = malloc(100);
	unsigned char * b = malloc(6000); /* more than is left from the first sbrk */
	char * const second_break = sbrk(0);
	printf("heap break %p -> %p\n", (void*)first_break, (void*)second_break);

	bool ok = a && b && second_break > first_break;
	if (ok)
	{
		fill(a, 0, 100, 1);
		fill(b, 0, 6000, 128);
		ok = resize(&a, 100, 1000, 1)
			&& resize(&b, 6000, 2000, 128)
			&& intact(a, 1000, 1);
	}
	free(b);
	b = ok ? malloc(3000) : NULL; /* reuses the space freed by b */
	if (b)
	{
		fill(b, 0, 3000, 7);
	}
	ok = ok && b && intact(a, 1000, 1) && intact(b, 3000, 7);
	free(b);
	free(a);

	/* the kernel bounds the heap, so this must fail rather than overrun it */
	void * const huge = malloc(64 * 1024);
	ok = ok && !huge;
	free(huge);
	return ok;
}

#ifdef NEWLIB_FP_HARDWARE

#define FP_MODE "hardware"
#define FPSCR_DZC 0x2u /* divide by zero cumulative flag (the same bit in AArch64's FPSR) */

#if defined(__aarch64__)
#define FP_STATUS_WRITE "msr fpsr, %0"
#define FP_STATUS_READ "mrs %0, fpsr"
#else
#define FP_STATUS_WRITE "vmsr fpscr, %0"
#define FP_STATUS_READ "vmrs %0, fpscr"
#endif

/* as wide as the register the status is moved through: the MSR and MRS of AArch64 take a 64 bit one */
typedef unsigned long fp_status_t;

/* the FPU itself must have raised the flag: a software floating point build never touches FPSCR */
static const char * hardware_test(void)
{
	volatile double one = 1.0;
	volatile double zero = 0.0;
	volatile double quotient = 0.0;
	fp_status_t fpscr = 0;
	__asm__ volatile (FP_STATUS_WRITE : : "r" ((fp_status_t)0) : "memory");
	quotient = one / zero;
	__asm__ volatile (FP_STATUS_READ : "=r" (fpscr) : : "memory");
	if ((fpscr & FPSCR_DZC) == 0)
	{
		return "FPSCR divide by zero flag not set";
	}
	return (quotient > 1.0e308) ? NULL : "divide by zero is not infinity";
}

#else

#define FP_MODE "software"

static const char * hardware_test(void)
{
	return NULL;
}

#endif

int main(void)
{
	printf("hello world from newlib\n");
	printf("malloc test %s\n", malloc_test() ? "passed" : "FAILED");
	const char * const failure = run_fp_tests();
	if (failure)
	{
		printf("fp test FAILED: %s\n", failure);
	}
	else
	{
		printf("fp test passed (" FP_MODE ")\n");
	}
	return 0;
}

static const char * run_fp_tests(void)
{
	const char * failure = series_test();
	if (failure)
	{
		return failure;
	}
	failure = newton_test();
	if (failure)
	{
		return failure;
	}
	failure = conversion_test();
	if (failure)
	{
		return failure;
	}
	failure = special_values_test();
	if (failure)
	{
		return failure;
	}
	failure = compare_test();
	if (failure)
	{
		return failure;
	}
	failure = precision_test();
	if (failure)
	{
		return failure;
	}
	failure = printf_test();
	if (failure)
	{
		return failure;
	}
	failure = parse_test();
	if (failure)
	{
		return failure;
	}
	return hardware_test();
}

/* sum of 1/n^2 for n = 1..1000, which is about 1.6439346 */
static const char * series_test(void)
{
	volatile double one = 1.0;
	volatile float one_float = 1.0f;
	double sum = 0.0;
	float sum_float = 0.0f;
	for (int term = 1; term <= SERIES_TERMS; term++)
	{
		sum += one / (double)(term * term);
		sum_float += one_float / (float)(term * term);
	}
	if (!within(sum, 1.64393, 1.64394))
	{
		return "double series sum";
	}
	return within_float(sum_float, 1.6438f, 1.6441f) ? NULL : "float series sum";
}

static const char * newton_test(void)
{
	volatile double target = 2.0;
	volatile float target_float = 2.0f;
	double root = target;
	float root_float = target_float;
	for (int round = 0; round < NEWTON_ROUNDS; round++)
	{
		root = 0.5 * (root + target / root);
		root_float = 0.5f * (root_float + target_float / root_float);
	}
	if (!within(root, 1.41421356237, 1.41421356238) || !within(root * root, 1.9999999999, 2.0000000001))
	{
		return "double square root";
	}
	return within_float(root_float, 1.41421f, 1.41422f) ? NULL : "float square root";
}

static const char * conversion_test(void)
{
	volatile int signed_value = -123456789;
	volatile double scale = 2.0;
	const double doubled = (double)signed_value * scale;
	if (!within(doubled, -246913578.5, -246913577.5))
	{
		return "int to double";
	}
	volatile double negative_fraction = -2.75;
	volatile double positive_fraction = 2.75;
	if ((int)negative_fraction != -2 || (int)positive_fraction != 2)
	{
		return "double to int truncation";
	}
	volatile unsigned int unsigned_value = 4000000000u;
	const double unsigned_double = (double)unsigned_value;
	if (!within(unsigned_double, 3999999999.5, 4000000000.5) || (unsigned int)unsigned_double != 4000000000u)
	{
		return "unsigned int to double";
	}
	volatile long long wide_value = 12884901893LL;
	const double wide_double = (double)wide_value;
	if (!within(wide_double, 12884901892.5, 12884901893.5) || (long long)wide_double != wide_value)
	{
		return "long long to double";
	}
	return NULL;
}

static const char * special_values_test(void)
{
	volatile double zero = 0.0;
	volatile double one = 1.0;
	const double infinity = one / zero;
	const double not_a_number = zero / zero;
	if (!(infinity > 1.0e308) || !(-infinity < -1.0e308))
	{
		return "infinity";
	}
	if (not_a_number < 0.0 || not_a_number > 0.0 || not_a_number <= 0.0 || not_a_number >= 0.0)
	{
		return "NaN compares as ordered";
	}
	return NULL;
}

static const char * compare_test(void)
{
	volatile double negative = -1.5;
	volatile double positive = 2.25;
	if (!(negative < positive) || !(positive > negative) || !(negative < 0.0) || !(positive > 0.0))
	{
		return "double comparison";
	}
	if (!within(negative * positive, -3.3751, -3.3749) || !within(negative + positive, 0.7499, 0.7501))
	{
		return "negative double arithmetic";
	}
	const double magnitude = (negative < 0.0) ? -negative : negative;
	if (!within(magnitude, 1.4999, 1.5001))
	{
		return "negation";
	}
	volatile float negative_float = -1.5f;
	volatile float positive_float = 2.25f;
	if (!(negative_float < positive_float) || !within_float(negative_float * positive_float, -3.3751f, -3.3749f))
	{
		return "float comparison";
	}
	return NULL;
}

/* float and double are different types, not two names for the same one */
static const char * precision_test(void)
{
	volatile double third = 1.0 / 3.0;
	const float narrowed = (float)third;
	const double widened = (double)narrowed;
	if (!within(widened - third, -1.0e-7, 1.0e-7) || same(widened, third))
	{
		return "double to float and back";
	}
	volatile float big_float = 16777216.0f;
	volatile float one_float = 1.0f;
	const float float_sum = big_float + one_float; /* 2^24 + 1 doesn't fit in a float */
	if (!within((double)float_sum, 16777215.5, 16777216.5))
	{
		return "float rounding";
	}
	volatile double big_double = 16777216.0;
	const double double_sum = big_double + 1.0;
	return within(double_sum, 16777216.5, 16777217.5) ? NULL : "double precision";
}

/* newlib's own formatting code, which does the arithmetic in the C library */
static const char * printf_test(void)
{
	char text[TEXT_SIZE];
	volatile double value = 3.140625;
	volatile double rounded = 2.5;
	volatile float small = -0.75f;
	volatile double large = 1.0e10;
	snprintf(text, sizeof text, "%f", value);
	if (strcmp(text, "3.140625") != 0)
	{
		return "printf %f";
	}
	snprintf(text, sizeof text, "%.3f", rounded);
	if (strcmp(text, "2.500") != 0)
	{
		return "printf %.3f";
	}
	snprintf(text, sizeof text, "%g", (double)small);
	if (strcmp(text, "-0.75") != 0)
	{
		return "printf %g of a float";
	}
	snprintf(text, sizeof text, "%g", large);
	if (strcmp(text, "1e+10") != 0)
	{
		return "printf %g exponent";
	}
	printf("fp printf: %f %g %.3f\n", value, (double)small, rounded);
	return NULL;
}

static const char * parse_test(void)
{
	char text[TEXT_SIZE];
	char * end = NULL;
	const double scaled = strtod("2.5e3xyz", &end);
	if (!within(scaled, 2499.999, 2500.001) || !end || *end != 'x')
	{
		return "strtod";
	}
	if (!within(strtod("-0.125", NULL), -0.12501, -0.12499) || !within(atof("3.75"), 3.7499, 3.7501))
	{
		return "strtod negative or atof";
	}
	volatile double original = 1.0 / 3.0;
	snprintf(text, sizeof text, "%.17g", original);
	if (!same(strtod(text, NULL), original))
	{
		return "double text round trip";
	}
	volatile float original_float = 0.1f;
	snprintf(text, sizeof text, "%.9g", (double)original_float);
	return same((double)strtof(text, NULL), (double)original_float) ? NULL : "float text round trip";
}

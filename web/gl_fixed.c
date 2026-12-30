/**
 * @file web/gl_fixed.c
 * @brief The part of desktop OpenGL's fixed functions that the classic renderer draws with, on WebGL 2.
 *
 * It holds the state OpenGL 1.x would hold (matrices, vertex arrays, two texture units, alpha test, fog, one clip
 * plane), and draws with a small shader made for the state in use. So src/renderer stays as upstream wrote it, and
 * everything it can draw on a desktop it can draw here.
 */

#define WEB_GL_FIXED_C
#include <GL/glew.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <emscripten/html5.h>

#define UNITS       2
#define STACK_DEPTH 8
#define POOL        256 // more than one surface's passes, so a locked array is never overwritten while in use

/* ---- matrices, column by column as OpenGL keeps them ---- */

typedef struct
{
	GLfloat m[STACK_DEPTH][16];
	int top;
} matrixStack_t;

static matrixStack_t modelview = { { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }, 0 };
static matrixStack_t projection = { { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }, 0 };
static matrixStack_t *stack      = &modelview;

/* Counts each change of what every program needs to know, so a program is told only what is new to it. */
static unsigned matrixChange = 1, fogChange = 1, clipChange = 1;

static const GLfloat *Top(const matrixStack_t *s)
{
	return s->m[s->top];
}

static void Multiply(GLfloat *out, const GLfloat *a, const GLfloat *b)
{
	int     i, j;
	GLfloat r[16];

	for (i = 0; i < 4; i++)
	{
		for (j = 0; j < 4; j++)
		{
			r[i * 4 + j] = a[j] * b[i * 4] + a[4 + j] * b[i * 4 + 1] + a[8 + j] * b[i * 4 + 2] + a[12 + j] * b[i * 4 + 3];
		}
	}
	memcpy(out, r, sizeof(r));
}

void FF_MatrixMode(GLenum mode)
{
	stack = (mode == GL_PROJECTION) ? &projection : &modelview;
}

void FF_LoadMatrixf(const GLfloat *m)
{
	memcpy(stack->m[stack->top], m, 16 * sizeof(GLfloat));
	matrixChange++;
}

void FF_LoadIdentity(void)
{
	static const GLfloat identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

	FF_LoadMatrixf(identity);
}

void FF_PushMatrix(void)
{
	if (stack->top < STACK_DEPTH - 1)
	{
		memcpy(stack->m[stack->top + 1], stack->m[stack->top], 16 * sizeof(GLfloat));
		stack->top++;
	}
}

void FF_PopMatrix(void)
{
	if (stack->top > 0)
	{
		stack->top--;
		matrixChange++;
	}
}

void FF_Ortho(double l, double r, double b, double t, double n, double f)
{
	GLfloat m[16] = { 0 };

	m[0]  = (GLfloat)(2 / (r - l));
	m[5]  = (GLfloat)(2 / (t - b));
	m[10] = (GLfloat)(-2 / (f - n));
	m[12] = (GLfloat)(-(r + l) / (r - l));
	m[13] = (GLfloat)(-(t + b) / (t - b));
	m[14] = (GLfloat)(-(f + n) / (f - n));
	m[15] = 1;
	Multiply(stack->m[stack->top], Top(stack), m);
	matrixChange++;
}

void FF_Translatef(GLfloat x, GLfloat y, GLfloat z)
{
	GLfloat m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

	m[12] = x;
	m[13] = y;
	m[14] = z;
	Multiply(stack->m[stack->top], Top(stack), m);
	matrixChange++;
}

/* ---- what is switched on ---- */

typedef struct
{
	const GLubyte *data;
	GLsizei stride;      ///< bytes from one vertex to the next
	GLsizei size;        ///< bytes of one vertex
	GLboolean enabled;
	GLboolean fresh;     ///< already with the graphics chip, in buffer at offset
	GLuint buffer;
	GLsizei offset;
} array_t;

enum { ARRAY_POSITION, ARRAY_COLOR, ARRAY_TEXCOORD0, ARRAY_TEXCOORD1, ARRAYS };

static array_t arrays[ARRAYS];
static int     activeUnit, clientUnit;
static GLsizei lockedCount;

static GLboolean textureOn[UNITS];
static GLenum    textureEnv[UNITS] = { GL_MODULATE, GL_MODULATE };
static GLboolean alphaTestOn, fogOn, clipOn;
static GLenum    alphaFunc = GL_ALWAYS;
static GLfloat   alphaRef;
static GLenum    fogMode     = GL_EXP;
static GLfloat   fogColor[4], fogDensity = 1, fogStart, fogEnd = 1;
static GLfloat   clipPlane[4]; ///< in front of the eye, not of the world

static GLfloat color[4] = { 1, 1, 1, 1 };
static GLfloat texcoord[2];

static void Switch(GLenum cap, GLboolean on)
{
	switch (cap)
	{
	case GL_TEXTURE_2D:
		textureOn[activeUnit] = on;
		break;
	case GL_ALPHA_TEST:
		alphaTestOn = on;
		break;
	case GL_FOG:
		fogOn = on;
		break;
	case GL_CLIP_PLANE0:
		clipOn = on;
		break;
	case GL_POLYGON_OFFSET_LINE:
		break; // outlines are for debugging, and WebGL has none
	default:
		if (on)
		{
			glEnable(cap);
		}
		else
		{
			glDisable(cap);
		}
		break;
	}
}

void FF_Enable(GLenum cap)
{
	Switch(cap, GL_TRUE);
}

void FF_Disable(GLenum cap)
{
	Switch(cap, GL_FALSE);
}

void FF_ActiveTexture(GLenum unit)
{
	activeUnit = (int)(unit - GL_TEXTURE0) & (UNITS - 1);
	glActiveTexture(unit);
}

void FF_ClientActiveTexture(GLenum unit)
{
	clientUnit = (int)(unit - GL_TEXTURE0) & (UNITS - 1);
}

void FF_TexEnvf(GLenum target, GLenum name, GLfloat value)
{
	if (target == GL_TEXTURE_ENV && name == GL_TEXTURE_ENV_MODE)
	{
		textureEnv[activeUnit] = (GLenum)value;
	}
}

void FF_AlphaFunc(GLenum func, GLfloat ref)
{
	alphaFunc = func;
	alphaRef  = ref;
}

void FF_ClipPlane(GLenum plane, const double *equation)
{
	const GLfloat *m = Top(&modelview);
	int           i;

	(void)plane;
	// the modelview matrix only turns and moves here, so turning the plane's direction is enough
	clipPlane[3] = (GLfloat)equation[3];
	for (i = 0; i < 3; i++)
	{
		clipPlane[i]  = (GLfloat)(m[i] * equation[0] + m[4 + i] * equation[1] + m[8 + i] * equation[2]);
		clipPlane[3] -= clipPlane[i] * m[12 + i];
	}
	clipChange++;
}

void FF_Fogi(GLenum name, GLint value)
{
	if (name == GL_FOG_MODE)
	{
		fogMode = (GLenum)value;
	}
}

void FF_Fogf(GLenum name, GLfloat value)
{
	GLfloat *was = (name == GL_FOG_DENSITY) ? &fogDensity : (name == GL_FOG_START) ? &fogStart : (name == GL_FOG_END) ? &fogEnd : NULL;

	if (was && *was != value)
	{
		*was = value;
		fogChange++;
	}
}

void FF_Fogfv(GLenum name, const GLfloat *value)
{
	if (name == GL_FOG_COLOR && memcmp(fogColor, value, sizeof(fogColor)))
	{
		memcpy(fogColor, value, sizeof(fogColor));
		fogChange++;
	}
}

void FF_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
	color[0] = r;
	color[1] = g;
	color[2] = b;
	color[3] = a;
}

void FF_TexCoord2f(GLfloat s, GLfloat t)
{
	texcoord[0] = s;
	texcoord[1] = t;
}

/* ---- one program for each kind of state ---- */

typedef struct
{
	GLuint id;
	GLint mvp, eyeDepth, clip, fogColor, fogRange;
	unsigned matrixSeen, fogSeen, clipSeen;
} program_t;

/* The pieces of a program's number. */
#define ENV_BITS   3
#define ENV_OFF    0
#define ENV_MOD    1
#define ENV_REP    2
#define ENV_ADD    3
#define ENV_DECAL  4
#define ALPHA_AT   (ENV_BITS * UNITS)
#define FOG_AT     (ALPHA_AT + 2)
#define CLIP_AT    (FOG_AT + 2)
#define PROGRAMS   (1 << (CLIP_AT + 1))

static program_t *programs[PROGRAMS];
static program_t *current;
static GLuint    ownProgram; ///< the renderer's own, in place of all of these while it is in use

static GLuint Compile(GLenum type, const char *text)
{
	GLuint shader = glCreateShader(type);
	GLint  ok     = 0;

	glShaderSource(shader, 1, &text, NULL);
	glCompileShader(shader);
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[512] = "";

		glGetShaderInfoLog(shader, sizeof(log), NULL, log);
		printf("web/gl_fixed.c: a shader did not compile: %s\n%s\n", log, text);
	}
	return shader;
}

static const char *EnvText(int env, int unit)
{
	static const char *text[UNITS][5] =
	{
		{ "", "c *= texture(u_tex0, v_uv0);\n", "c = texture(u_tex0, v_uv0);\n",
		  "{ vec4 t = texture(u_tex0, v_uv0); c = vec4(min(c.rgb + t.rgb, 1.0), c.a * t.a); }\n",
		  "{ vec4 t = texture(u_tex0, v_uv0); c.rgb = mix(c.rgb, t.rgb, t.a); }\n" },
		{ "", "c *= texture(u_tex1, v_uv1);\n", "c = texture(u_tex1, v_uv1);\n",
		  "{ vec4 t = texture(u_tex1, v_uv1); c = vec4(min(c.rgb + t.rgb, 1.0), c.a * t.a); }\n",
		  "{ vec4 t = texture(u_tex1, v_uv1); c.rgb = mix(c.rgb, t.rgb, t.a); }\n" }
	};

	return text[unit][env];
}

static program_t *Build(int key)
{
	static const char *alphaText[4] = { "", "if (c.a <= 0.0) discard;\n", "if (c.a >= 0.5) discard;\n", "if (c.a < 0.5) discard;\n" };
	static const char *fogText[3]   =
	{
		"",
		"c.rgb = mix(u_fogColor, c.rgb, clamp((u_fogRange.y - v_depth) * u_fogRange.x, 0.0, 1.0));\n",
		"c.rgb = mix(u_fogColor, c.rgb, clamp(exp(-u_fogRange.x * v_depth), 0.0, 1.0));\n"
	};
	int       env0 = key & 7, env1 = (key >> ENV_BITS) & 7, alpha = (key >> ALPHA_AT) & 3, fog = (key >> FOG_AT) & 3, clip = key >> CLIP_AT;
	program_t *p = calloc(1, sizeof(*p));
	char      vertex[1600], fragment[1600];
	GLint     ok = 0;

	// "invariant": a second pass draws only where its depth equals the first's, whichever programs the two have
	snprintf(vertex, sizeof(vertex), "#version 300 es\nprecision highp float;\ninvariant gl_Position;\n"
	                                 "layout(location=0) in vec3 a_position;\nlayout(location=1) in vec4 a_color;\n"
	                                 "layout(location=2) in vec2 a_uv0;\nlayout(location=3) in vec2 a_uv1;\nuniform mat4 u_mvp;\nout vec4 v_color;\n%s%s%s%s"
	                                 "void main() {\nvec4 p = vec4(a_position, 1.0);\ngl_Position = u_mvp * p;\nv_color = a_color;\n%s%s%s%s}\n",
	         env0 ? "out vec2 v_uv0;\n" : "", env1 ? "out vec2 v_uv1;\n" : "", fog ? "uniform vec4 u_eyeDepth;\nout float v_depth;\n" : "",
	         clip ? "uniform vec4 u_clip;\nout float v_clip;\n" : "", env0 ? "v_uv0 = a_uv0;\n" : "", env1 ? "v_uv1 = a_uv1;\n" : "",
	         fog ? "v_depth = abs(dot(u_eyeDepth, p));\n" : "", clip ? "v_clip = dot(u_clip, p);\n" : "");
	snprintf(fragment, sizeof(fragment), "#version 300 es\nprecision highp float;\nin vec4 v_color;\nout vec4 o_color;\n%s%s%s%s"
	                                     "void main() {\n%svec4 c = v_color;\n%s%s%s%so_color = c;\n}\n",
	         env0 ? "uniform sampler2D u_tex0;\nin vec2 v_uv0;\n" : "", env1 ? "uniform sampler2D u_tex1;\nin vec2 v_uv1;\n" : "",
	         fog ? "uniform vec3 u_fogColor;\nuniform vec2 u_fogRange;\nin float v_depth;\n" : "", clip ? "in float v_clip;\n" : "",
	         clip ? "if (v_clip < 0.0) discard;\n" : "", EnvText(env0, 0), EnvText(env1, 1), alphaText[alpha], fogText[fog]);

	p->id = glCreateProgram();
	glAttachShader(p->id, Compile(GL_VERTEX_SHADER, vertex));
	glAttachShader(p->id, Compile(GL_FRAGMENT_SHADER, fragment));
	glLinkProgram(p->id);
	glGetProgramiv(p->id, GL_LINK_STATUS, &ok);
	if (!ok)
	{
		char log[512] = "";

		glGetProgramInfoLog(p->id, sizeof(log), NULL, log);
		printf("web/gl_fixed.c: program %i did not link: %s\n", key, log);
	}
	glUseProgram(p->id);
	glUniform1i(glGetUniformLocation(p->id, "u_tex0"), 0);
	glUniform1i(glGetUniformLocation(p->id, "u_tex1"), 1);
	p->mvp      = glGetUniformLocation(p->id, "u_mvp");
	p->eyeDepth = glGetUniformLocation(p->id, "u_eyeDepth");
	p->clip     = glGetUniformLocation(p->id, "u_clip");
	p->fogColor = glGetUniformLocation(p->id, "u_fogColor");
	p->fogRange = glGetUniformLocation(p->id, "u_fogRange");
	current     = p;
	return programs[key] = p;
}

static int EnvKey(int unit)
{
	if (!textureOn[unit])
	{
		return ENV_OFF;
	}
	switch (textureEnv[unit])
	{
	case GL_REPLACE:
		return ENV_REP;
	case GL_ADD:
		return ENV_ADD;
	case GL_DECAL:
		return ENV_DECAL;
	default:
		return ENV_MOD;
	}
}

static int AlphaKey(void)
{
	if (!alphaTestOn)
	{
		return 0;
	}
	// the renderer has these three only (GLS_ATEST_GT_0, LT_80, GE_80)
	return (alphaFunc == GL_GREATER) ? 1 : (alphaFunc == GL_LESS) ? 2 : (alphaFunc == GL_GEQUAL) ? 3 : 0;
}

static void UseProgram(void)
{
	const GLfloat *mv = Top(&modelview);
	int           fog = fogOn ? ((fogMode == GL_LINEAR) ? 1 : 2) : 0;
	int           key = EnvKey(0) | (EnvKey(1) << ENV_BITS) | (AlphaKey() << ALPHA_AT) | (fog << FOG_AT) | ((clipOn ? 1 : 0) << CLIP_AT);
	program_t     *p;
	GLboolean     moved;

	if (ownProgram)
	{
		return;
	}
	p     = programs[key] ? programs[key] : Build(key);
	moved = p->matrixSeen != matrixChange;
	if (current != p)
	{
		glUseProgram(p->id);
		current = p;
	}
	if (moved)
	{
		static GLfloat  mvp[16];
		static unsigned made;

		if (made != matrixChange)
		{
			Multiply(mvp, Top(&projection), mv);
			made = matrixChange;
		}
		glUniformMatrix4fv(p->mvp, 1, GL_FALSE, mvp);
		p->matrixSeen = matrixChange;
		if (fog)
		{
			glUniform4f(p->eyeDepth, mv[2], mv[6], mv[10], mv[14]);
		}
	}
	if (fog && p->fogSeen != fogChange)
	{
		glUniform3f(p->fogColor, fogColor[0], fogColor[1], fogColor[2]);
		if (fog == 1)
		{
			glUniform2f(p->fogRange, (fogEnd != fogStart) ? 1 / (fogEnd - fogStart) : 1, fogEnd);
		}
		else
		{
			glUniform2f(p->fogRange, fogDensity, 0);
		}
		p->fogSeen = fogChange;
	}
	if (clipOn && (moved || p->clipSeen != clipChange))
	{
		GLfloat plane[4];
		int     i;

		for (i = 0; i < 4; i++)
		{
			plane[i] = clipPlane[0] * mv[i * 4] + clipPlane[1] * mv[i * 4 + 1] + clipPlane[2] * mv[i * 4 + 2] + clipPlane[3] * mv[i * 4 + 3];
		}
		glUniform4fv(p->clip, 1, plane);
		p->clipSeen = clipChange;
	}
}

/* ---- vertex arrays ---- */

static GLuint  vertexPool[POOL], indexPool[POOL];
static int     nextVertexBuffer, nextIndexBuffer;
static GLubyte *staging;
static GLsizei stagingSize;

static GLubyte *Staging(GLsizei size)
{
	if (size > stagingSize)
	{
		stagingSize = size + size / 2;
		staging     = realloc(staging, stagingSize);
	}
	return staging;
}

static GLuint Upload(GLenum target, const void *data, GLsizei size)
{
	GLuint *pool = (target == GL_ARRAY_BUFFER) ? vertexPool : indexPool;
	int    *next = (target == GL_ARRAY_BUFFER) ? &nextVertexBuffer : &nextIndexBuffer;
	GLuint buffer;

	if (!pool[0])
	{
		glGenBuffers(POOL, pool);
	}
	buffer = pool[*next];
	*next  = (*next + 1) % POOL;
	glBindBuffer(target, buffer);
	glBufferData(target, size, data, GL_STREAM_DRAW);
	return buffer;
}

static array_t *ClientArray(GLenum array)
{
	return (array == GL_VERTEX_ARRAY) ? &arrays[ARRAY_POSITION] : (array == GL_COLOR_ARRAY) ? &arrays[ARRAY_COLOR] : &arrays[ARRAY_TEXCOORD0 + clientUnit];
}

void FF_EnableClientState(GLenum array)
{
	ClientArray(array)->enabled = GL_TRUE;
}

void FF_DisableClientState(GLenum array)
{
	ClientArray(array)->enabled = GL_FALSE;
}

static void Point(array_t *a, GLsizei size, GLsizei stride, const void *pointer)
{
	a->data   = pointer;
	a->size   = size;
	a->stride = stride ? stride : size;
	a->fresh  = GL_FALSE;
}

/* The renderer has one type for each array: floats, and bytes for colors. */
void FF_VertexPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)
{
	(void)type;
	Point(&arrays[ARRAY_POSITION], size * (GLsizei)sizeof(GLfloat), stride, pointer);
}

void FF_ColorPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)
{
	(void)type;
	Point(&arrays[ARRAY_COLOR], size, stride, pointer);
}

void FF_TexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)
{
	(void)type;
	Point(&arrays[ARRAY_TEXCOORD0 + clientUnit], size * (GLsizei)sizeof(GLfloat), stride, pointer);
}

static void Forget(void)
{
	int i;

	for (i = 0; i < ARRAYS; i++)
	{
		arrays[i].fresh = GL_FALSE;
	}
}

/* Between these two the arrays stay as they are, so each is sent once for all of a surface's passes. It is sent with
 * the first drawing that uses it, not here: the renderer fills some of them after locking. */
void FF_LockArrays(GLint first, GLsizei count)
{
	Forget();
	lockedCount = first + count;
}

void FF_UnlockArrays(void)
{
	Forget();
	lockedCount = 0;
}

static GLboolean Needed(int i)
{
	return arrays[i].enabled && arrays[i].data && (i < ARRAY_TEXCOORD0 || textureOn[i - ARRAY_TEXCOORD0]);
}

/* Sends what the next drawing needs and the graphics chip does not have yet, in one go. */
static void SendArrays(GLsizei count)
{
	GLsizei at[ARRAYS], total = 0;
	GLubyte *out;
	GLuint  buffer;
	int     i;

	for (i = 0; i < ARRAYS; i++)
	{
		at[i] = -1;
		if (!Needed(i) || arrays[i].fresh)
		{
			continue;
		}
		at[i]  = total;
		total += count * arrays[i].size;
	}
	if (!total)
	{
		return;
	}
	out = Staging(total);
	for (i = 0; i < ARRAYS; i++)
	{
		const array_t *a = &arrays[i];
		GLubyte       *to = out + at[i];
		const GLubyte *from = a->data;
		GLsizei       n;

		if (at[i] < 0)
		{
			continue;
		}
		if (a->stride == a->size)
		{
			memcpy(to, from, count * a->size);
		}
		else if (a->size == 12)
		{
			for (n = 0; n < count; n++, to += 12, from += a->stride)
			{
				memcpy(to, from, 12);
			}
		}
		else if (a->size == 8)
		{
			for (n = 0; n < count; n++, to += 8, from += a->stride)
			{
				memcpy(to, from, 8);
			}
		}
		else
		{
			for (n = 0; n < count; n++, to += a->size, from += a->stride)
			{
				memcpy(to, from, a->size);
			}
		}
	}
	buffer = Upload(GL_ARRAY_BUFFER, out, total);
	for (i = 0; i < ARRAYS; i++)
	{
		if (at[i] >= 0)
		{
			arrays[i].buffer = buffer;
			arrays[i].offset = at[i];
			arrays[i].fresh  = lockedCount > 0;
		}
	}
}

static void Attribute(int i, GLboolean on)
{
	static GLboolean was[ARRAYS];

	if (was[i] != on)
	{
		was[i] = on;
		if (on)
		{
			glEnableVertexAttribArray(i);
		}
		else
		{
			glDisableVertexAttribArray(i);
		}
	}
}

static void PointAttribute(int i, GLsizei stride, GLsizei offset)
{
	if (i == ARRAY_COLOR)
	{
		glVertexAttribPointer(i, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, (const void *)(size_t)offset);
	}
	else
	{
		glVertexAttribPointer(i, (i == ARRAY_POSITION) ? 3 : 2, GL_FLOAT, GL_FALSE, stride, (const void *)(size_t)offset);
	}
}

void FF_DrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	static GLushort sent[1 << 16];
	static GLsizei  sentCount;
	static GLuint   sentBuffer;
	const GLuint    *from = indices;
	GLsizei         i, vertexes = lockedCount;
	GLuint          bound = 0;
	GLboolean       same  = sentCount == count;

	(void)type; // always GL_UNSIGNED_INT
	if (count < 1 || count > (GLsizei)(sizeof(sent) / sizeof(sent[0])) || !arrays[ARRAY_POSITION].data)
	{
		return;
	}
	// a surface has a few thousand vertexes at most, so two bytes are enough for each; a pass often repeats the last one's
	for (i = 0; i < count; i++)
	{
		if (sent[i] != (GLushort)from[i])
		{
			sent[i] = (GLushort)from[i];
			same    = GL_FALSE;
		}
	}
	if (!vertexes)
	{
		for (i = 0; i < count; i++)
		{
			if ((GLsizei)from[i] >= vertexes)
			{
				vertexes = (GLsizei)from[i] + 1;
			}
		}
	}

	UseProgram();
	SendArrays(vertexes);
	for (i = 0; i < ARRAYS; i++)
	{
		GLboolean on = Needed(i);

		Attribute(i, on);
		if (on)
		{
			if (bound != arrays[i].buffer)
			{
				bound = arrays[i].buffer;
				glBindBuffer(GL_ARRAY_BUFFER, bound);
			}
			PointAttribute(i, arrays[i].size, arrays[i].offset);
		}
	}
	if (!arrays[ARRAY_COLOR].enabled)
	{
		glVertexAttrib4fv(ARRAY_COLOR, color);
	}
	if (same)
	{
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sentBuffer);
	}
	else
	{
		sentBuffer = Upload(GL_ELEMENT_ARRAY_BUFFER, sent, count * (GLsizei)sizeof(sent[0]));
		sentCount  = count;
	}
	glDrawElements(mode, count, GL_UNSIGNED_SHORT, NULL);
}

/* ---- glBegin and glEnd ---- */

typedef struct
{
	GLfloat position[3];
	GLfloat texcoord[2];
	GLubyte color[4];
} vertex_t;

static vertex_t *vertexes;
static int      vertexCount, vertexSpace;
static GLenum   beginMode;

static GLubyte ToByte(GLfloat f)
{
	return (GLubyte)((f <= 0) ? 0 : (f >= 1) ? 255 : f * 255 + 0.5f);
}

static vertex_t *NewVertex(void)
{
	if (vertexCount == vertexSpace)
	{
		vertexSpace = vertexSpace ? vertexSpace * 2 : 1024;
		vertexes    = realloc(vertexes, vertexSpace * sizeof(vertex_t));
	}
	return &vertexes[vertexCount++];
}

void FF_Begin(GLenum mode)
{
	beginMode   = mode;
	vertexCount = 0;
}

void FF_Vertex3f(GLfloat x, GLfloat y, GLfloat z)
{
	int      corner = vertexCount % 6;
	vertex_t *v;

	// a quad is two triangles: its fourth corner comes after the first and the third again
	if (beginMode == GL_QUADS && corner == 3)
	{
		vertex_t again[2];

		again[0] = vertexes[vertexCount - 3];
		again[1] = vertexes[vertexCount - 1];
		*NewVertex() = again[0];
		*NewVertex() = again[1];
	}
	v              = NewVertex();
	v->position[0] = x;
	v->position[1] = y;
	v->position[2] = z;
	v->texcoord[0] = texcoord[0];
	v->texcoord[1] = texcoord[1];
	v->color[0]    = ToByte(color[0]);
	v->color[1]    = ToByte(color[1]);
	v->color[2]    = ToByte(color[2]);
	v->color[3]    = ToByte(color[3]);
}

void FF_End(void)
{
	GLenum mode  = beginMode;
	int    count = vertexCount;

	switch (mode)
	{
	case GL_QUADS:
		mode   = GL_TRIANGLES;
		count -= count % 6;
		break;
	case GL_QUAD_STRIP:
		mode = GL_TRIANGLE_STRIP;
		break;
	case GL_POLYGON:
		mode = GL_TRIANGLE_FAN;
		break;
	default:
		break;
	}
	if (count < 1)
	{
		return;
	}
	UseProgram();
	Upload(GL_ARRAY_BUFFER, vertexes, count * (GLsizei)sizeof(vertex_t));
	Attribute(ARRAY_POSITION, GL_TRUE);
	Attribute(ARRAY_COLOR, GL_TRUE);
	Attribute(ARRAY_TEXCOORD0, GL_TRUE);
	Attribute(ARRAY_TEXCOORD1, GL_FALSE);
	PointAttribute(ARRAY_POSITION, sizeof(vertex_t), offsetof(vertex_t, position));
	PointAttribute(ARRAY_TEXCOORD0, sizeof(vertex_t), offsetof(vertex_t, texcoord));
	PointAttribute(ARRAY_COLOR, sizeof(vertex_t), offsetof(vertex_t, color));
	glDrawArrays(mode, 0, count);
}

/* ---- textures and reading back ---- */

/* WebGL wants the same format inside as given, and the renderer always gives RGBA. Where it asks for fewer channels
 * the ones it leaves out hold nothing it uses: an image without transparency has 255 there. */
void FF_TexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLint border, GLenum format,
                   GLenum type, const void *pixels)
{
	(void)internalFormat;
	glTexImage2D(target, level, (GLint)format, width, height, border, format, type, pixels);
}

void FF_CopyTexImage2D(GLenum target, GLint level, GLenum internalFormat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border)
{
	(void)internalFormat;
	glCopyTexImage2D(target, level, GL_RGB, x, y, width, height, border);
}

void FF_TexParameterf(GLenum target, GLenum name, GLfloat value)
{
	if (name == GL_GENERATE_MIPMAP || ((name == GL_TEXTURE_WRAP_S || name == GL_TEXTURE_WRAP_T) && value != GL_REPEAT && value != GL_CLAMP_TO_EDGE && value != GL_CLAMP))
	{
		return;
	}
	glTexParameterf(target, name, (value == GL_CLAMP) ? GL_CLAMP_TO_EDGE : value);
}

void FF_GetIntegerv(GLenum name, GLint *value)
{
	if (name == GL_MAX_TEXTURE_UNITS)
	{
		*value = UNITS;
		return;
	}
	glGetIntegerv(name, value);
}

/* For pictures of the screen. WebGL reads RGBA only. */
void FF_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels)
{
	GLint   align = 4;
	GLsizei row, column, line;
	GLubyte *rgba;

	if (format != GL_RGB || type != GL_UNSIGNED_BYTE)
	{
		if (format == GL_RGBA)
		{
			glReadPixels(x, y, width, height, format, type, pixels);
		}
		return;
	}
	rgba = malloc((size_t)width * height * 4);
	if (!rgba)
	{
		return;
	}
	glGetIntegerv(GL_PACK_ALIGNMENT, &align);
	glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	line = (width * 3 + align - 1) / align * align;
	for (row = 0; row < height; row++)
	{
		GLubyte       *to   = (GLubyte *)pixels + row * line;
		const GLubyte *from = rgba + row * width * 4;

		for (column = 0; column < width; column++, to += 3, from += 4)
		{
			to[0] = from[0];
			to[1] = from[1];
			to[2] = from[2];
		}
	}
	free(rgba);
}

/* ---- the renderer's own shaders, written for OpenGL 2 ---- */

/* The same shader in WebGL's language: its built-in names become the arrays' places above. */
void FF_ShaderSource(GLuint shader, GLsizei count, const char **text, const GLint *length)
{
	static const char *names[][2] =
	{
		{ "#version 110\n",      ""                             },
		{ "gl_MultiTexCoord0",   "vec4(a_uv0, 0.0, 1.0)"        },
		{ "gl_TexCoord[0]",      "v_uv"                         },
		{ "gl_Vertex",           "vec4(a_position, 1.0)"        },
		{ "gl_FragColor",        "o_color"                      },
		{ "texture2D",           "texture"                      }
	};
	char       made[2048];
	const char *from = text[0], *whole = made;
	GLint      type  = 0;
	size_t     at;
	int        i;

	(void)count;
	(void)length;
	glGetShaderiv(shader, GL_SHADER_TYPE, &type);
	at = snprintf(made, sizeof(made), "#version 300 es\nprecision highp float;\n%s", (type == GL_VERTEX_SHADER)
	              ? "layout(location=0) in vec3 a_position;\nlayout(location=2) in vec2 a_uv0;\nout vec4 v_uv;\n"
	              : "in vec4 v_uv;\nout vec4 o_color;\n");
	while (*from && at < sizeof(made) - 64)
	{
		for (i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
		{
			size_t n = strlen(names[i][0]);

			if (!strncmp(from, names[i][0], n))
			{
				at   += snprintf(made + at, sizeof(made) - at, "%s", names[i][1]);
				from += n;
				break;
			}
		}
		if (i == (int)(sizeof(names) / sizeof(names[0])))
		{
			made[at++] = *from++;
		}
	}
	made[at] = 0;
	glShaderSource(shader, 1, &whole, NULL);
}

void FF_GetObjectParameteriv(GLuint object, GLenum name, GLint *value)
{
	if (glIsProgram(object))
	{
		glGetProgramiv(object, name, value);
	}
	else
	{
		glGetShaderiv(object, name, value);
	}
}

void FF_GetInfoLog(GLuint object, GLsizei max, GLsizei *length, char *log)
{
	if (glIsProgram(object))
	{
		glGetProgramInfoLog(object, max, length, log);
	}
	else
	{
		glGetShaderInfoLog(object, max, length, log);
	}
}

void FF_DeleteObject(GLuint object)
{
	if (glIsProgram(object))
	{
		glDeleteProgram(object);
	}
	else
	{
		glDeleteShader(object);
	}
}

void FF_UseProgramObject(GLuint program)
{
	ownProgram = program;
	current    = NULL;
	if (program)
	{
		glUseProgram(program);
	}
}

/* 24 bits is the most depth WebGL keeps without going to fractions. */
void FF_RenderbufferStorage(GLenum target, GLsizei samples, GLenum format, GLsizei width, GLsizei height)
{
	glRenderbufferStorageMultisample(target, samples, (format == GL_DEPTH_COMPONENT32) ? GL_DEPTH_COMPONENT24 : format, width, height);
}

/* ---- what GLEW itself offers ---- */

GLboolean glewExperimental = GL_FALSE;

GLenum glewInit(void)
{
	return GLEW_OK;
}

const GLubyte *glewGetString(GLenum name)
{
	(void)name;
	return (const GLubyte *)"none: WebGL 2";
}

const GLubyte *glewGetErrorString(GLenum error)
{
	(void)error;
	return (const GLubyte *)"no error";
}

GLboolean WebGL_HasAnisotropy(void)
{
	return emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(), "EXT_texture_filter_anisotropic");
}

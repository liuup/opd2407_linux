// Can Mesa create a GBM device on mediatek-drm and allocate a scanout BO?  Usage: gbm_probe [/dev/dri/cardN]
#include <fcntl.h>
#include <stdio.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
int main(int argc, char **argv)
{
	const char *card = argc > 1 ? argv[1] : "/dev/dri/card1";
	int fd = open(card, O_RDWR | O_CLOEXEC);
	if (fd < 0) { perror(card); return 1; }
	struct gbm_device *g = gbm_create_device(fd);
	if (!g) { printf("gbm_create_device failed\n"); return 1; }
	printf("gbm backend: %s\n", gbm_device_get_backend_name(g));
	struct gbm_bo *bo = gbm_bo_create(g, 2800, 2000, GBM_FORMAT_XRGB8888,
					  GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
	if (!bo) { printf("gbm_bo_create(SCANOUT|RENDERING) failed\n"); return 1; }
	printf("bo stride %u modifier 0x%llx fd %d\n", gbm_bo_get_stride(bo),
	       (unsigned long long)gbm_bo_get_modifier(bo), gbm_bo_get_fd(bo));
	uint32_t fb, h[4] = { gbm_bo_get_handle(bo).u32 }, p[4] = { gbm_bo_get_stride(bo) }, o[4] = { 0 };
	printf("AddFB2: %s\n", drmModeAddFB2(fd, 2800, 2000, DRM_FORMAT_XRGB8888, h, p, o, &fb, 0) ? "failed" : "ok");
	/* EGL on this GBM device: what glamor would get */
	EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, g, NULL);
	EGLint maj, min;
	if (!eglInitialize(d, &maj, &min)) { printf("eglInitialize on GBM failed 0x%x\n", eglGetError()); return 1; }
	printf("EGL %d.%d %s\n", maj, min, eglQueryString(d, EGL_VENDOR));
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLint ca[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ca);
	if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { printf("context failed 0x%x\n", eglGetError()); return 1; }
	printf("GL_RENDERER: %s\nGL_VERSION: %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	return 0;
}

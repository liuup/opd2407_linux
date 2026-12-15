// Zero-copy proof of concept for OPD2407: the GPU (PanVK on mali_kbase) renders straight into
// KMS scanout buffers of mediatek-drm.
//
//   mediatek-drm dumb buffer --PRIME--> dma-buf --VK_EXT_external_memory_dma_buf--> VkImage (linear)
//   Vulkan dynamic rendering (clear + moving rects) --> fence --> drmModePageFlip
//
// No CPU copy anywhere. Needs DRM master on the card (stop the display manager first).
// Usage: kms_vk_zc [/dev/dri/cardN] [frames]
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <linux/dma-heap.h>
#include <sys/ioctl.h>
#include <vulkan/vulkan.h>

#define CHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { \
	fprintf(stderr, "%s:%d %s -> %d\n", __FILE__, __LINE__, #x, r_); exit(1); } } while (0)
#define NBUF 2

struct buf {
	uint32_t handle, pitch, fb;
	uint64_t size;
	int fd;
	VkImage img;
	VkDeviceMemory mem;
	VkImageView view;
};

static double now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int flip_pending;
static void flip_handler(int fd, unsigned int seq, unsigned int s, unsigned int us, void *data)
{
	(void)fd; (void)seq; (void)s; (void)us; (void)data;
	flip_pending = 0;
}

int main(int argc, char **argv)
{
	const char *card = argc > 1 ? argv[1] : "/dev/dri/card1";
	int frames = argc > 2 ? atoi(argv[2]) : 600;
	int fd = open(card, O_RDWR | O_CLOEXEC);
	if (fd < 0) { perror(card); return 1; }
	if (drmSetMaster(fd)) fprintf(stderr, "warning: drmSetMaster: %s\n", strerror(errno));

	/* ---- KMS: connected connector, its preferred mode, a CRTC ---- */
	drmModeRes *res = drmModeGetResources(fd);
	drmModeConnector *conn = NULL;
	for (int i = 0; i < res->count_connectors && !conn; i++) {
		drmModeConnector *c = drmModeGetConnector(fd, res->connectors[i]);
		if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes) conn = c;
		else drmModeFreeConnector(c);
	}
	if (!conn) { fprintf(stderr, "no connected connector\n"); return 1; }
	drmModeModeInfo mode = conn->modes[0];
	for (int i = 0; i < conn->count_modes; i++)
		if (conn->modes[i].type & DRM_MODE_TYPE_PREFERRED) { mode = conn->modes[i]; break; }
	uint32_t crtc = 0;
	drmModeEncoder *enc = drmModeGetEncoder(fd, conn->encoder_id ? conn->encoder_id : conn->encoders[0]);
	if (enc && enc->crtc_id) crtc = enc->crtc_id;
	for (int i = 0; !crtc && i < res->count_crtcs; i++)
		if (enc && (enc->possible_crtcs & (1u << i))) crtc = res->crtcs[i];
	uint32_t W = mode.hdisplay, H = mode.vdisplay;
	printf("connector %u, crtc %u, mode %s %ux%u@%u\n", conn->connector_id, crtc, mode.name, W, H, mode.vrefresh);

	/* ---- scanout buffers: dumb BOs exported as dma-buf ---- */
	struct buf b[NBUF];
	/* ZC_HEAP=<name>: scanout buffers from /dev/dma_heap/<name>, imported into KMS via PRIME
	 * (instead of KMS dumb buffers) */
	const char *heap = getenv("ZC_HEAP");
	int hfd = -1;
	if (heap) {
		char path[128]; snprintf(path, sizeof path, "/dev/dma_heap/%s", heap);
		hfd = open(path, O_RDWR | O_CLOEXEC);
		if (hfd < 0) { perror(path); return 1; }
	}
	for (int i = 0; i < NBUF; i++) {
		struct drm_mode_create_dumb cd = { .width = W, .height = H, .bpp = 32 };
		if (heap) {
			cd.pitch = W * 4; cd.size = (uint64_t)cd.pitch * H;
			struct dma_heap_allocation_data ha = { .len = cd.size, .fd_flags = O_RDWR | O_CLOEXEC };
			if (ioctl(hfd, DMA_HEAP_IOCTL_ALLOC, &ha)) { perror("DMA_HEAP_IOCTL_ALLOC"); return 1; }
			if (drmPrimeFDToHandle(fd, ha.fd, &cd.handle)) { perror("PrimeFDToHandle"); return 1; }
			close(ha.fd);
		} else if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &cd)) { perror("CREATE_DUMB"); return 1; }
		b[i].handle = cd.handle; b[i].pitch = cd.pitch; b[i].size = cd.size;
		uint32_t handles[4] = { cd.handle }, pitches[4] = { cd.pitch }, offsets[4] = { 0 };
		if (drmModeAddFB2(fd, W, H, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &b[i].fb, 0)) {
			perror("AddFB2"); return 1;
		}
		if (drmPrimeHandleToFD(fd, cd.handle, DRM_CLOEXEC | DRM_RDWR, &b[i].fd)) { perror("PrimeHandleToFD"); return 1; }
		printf("buf%d: handle %u pitch %u size %llu fb %u dmabuf fd %d\n", i, cd.handle, cd.pitch,
		       (unsigned long long)cd.size, b[i].fb, b[i].fd);
	}

	/* ---- Vulkan ---- */
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
	VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
	VkInstance inst; CHECK(vkCreateInstance(&ici, NULL, &inst));
	uint32_t n = 1; VkPhysicalDevice pd; vkEnumeratePhysicalDevices(inst, &n, &pd);
	if (!n) { fprintf(stderr, "no Vulkan device\n"); return 1; }
	VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp);
	printf("Vulkan: %s\n", pp.deviceName);
	const char *dext[] = { "VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf",
			       "VK_EXT_image_drm_format_modifier", "VK_EXT_queue_family_foreign" };
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
					.queueCount = 1, .pQueuePriorities = &prio };
	VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
						 .dynamicRendering = VK_TRUE, .synchronization2 = VK_TRUE };
	VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1,
				   .pQueueCreateInfos = &qci, .enabledExtensionCount = 4, .ppEnabledExtensionNames = dext };
	VkDevice dev; CHECK(vkCreateDevice(pd, &dci, NULL, &dev));
	VkQueue q; vkGetDeviceQueue(dev, 0, 0, &q);
	PFN_vkGetMemoryFdPropertiesKHR getFdProps =
		(PFN_vkGetMemoryFdPropertiesKHR)vkGetDeviceProcAddr(dev, "vkGetMemoryFdPropertiesKHR");
	VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);

	/* ZC_SRC=dumb (default: imported KMS dumb BOs) | linear | optimal (Vulkan-owned images, for comparison) */
	const char *src = getenv("ZC_SRC") ? getenv("ZC_SRC") : "dumb";
	for (int i = 0; i < NBUF && strcmp(src, "dumb"); i++) {
		VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_B8G8R8A8_UNORM, .extent = { W, H, 1 },
			.mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
			.tiling = strcmp(src, "linear") ? VK_IMAGE_TILING_OPTIMAL : VK_IMAGE_TILING_LINEAR,
			.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
		CHECK(vkCreateImage(dev, &ic, NULL, &b[i].img));
		VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, b[i].img, &mr);
		uint32_t type = 0;
		while (!(mr.memoryTypeBits & (1u << type)) ||
		       !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) type++;
		VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
					     .allocationSize = mr.size, .memoryTypeIndex = type };
		CHECK(vkAllocateMemory(dev, &mai, NULL, &b[i].mem));
		CHECK(vkBindImageMemory(dev, b[i].img, b[i].mem, 0));
		printf("buf%d: Vulkan-owned %s image (type %u)\n", i, src, type);
	}
	for (int i = 0; i < NBUF; i++) {
		if (!strcmp(src, "dumb")) {
		VkSubresourceLayout plane = { .offset = 0, .size = b[i].size, .rowPitch = b[i].pitch };
			VkImageDrmFormatModifierExplicitCreateInfoEXT mod = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT,
				.drmFormatModifier = DRM_FORMAT_MOD_LINEAR, .drmFormatModifierPlaneCount = 1,
				.pPlaneLayouts = &plane };
			VkExternalMemoryImageCreateInfo emi = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
				.pNext = &mod, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT };
			VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &emi,
				.imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_B8G8R8A8_UNORM, .extent = { W, H, 1 },
				.mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
				.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
				.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
				.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
			CHECK(vkCreateImage(dev, &ic, NULL, &b[i].img));
			VkMemoryFdPropertiesKHR fp = { .sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR };
			CHECK(getFdProps(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, b[i].fd, &fp));
			VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, b[i].img, &mr);
			uint32_t bits = mr.memoryTypeBits & fp.memoryTypeBits, type = 0;
			while (type < mp.memoryTypeCount && !(bits & (1u << type))) type++;
			if (type == mp.memoryTypeCount) { fprintf(stderr, "no memory type (img 0x%x fd 0x%x)\n",
				mr.memoryTypeBits, fp.memoryTypeBits); return 1; }
			VkMemoryDedicatedAllocateInfo ded = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
							      .image = b[i].img };
			VkImportMemoryFdInfoKHR imp = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, .pNext = &ded,
				.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, .fd = dup(b[i].fd) };
			VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp,
						     .allocationSize = mr.size > b[i].size ? mr.size : b[i].size,
						     .memoryTypeIndex = type };
			CHECK(vkAllocateMemory(dev, &mai, NULL, &b[i].mem));
			CHECK(vkBindImageMemory(dev, b[i].img, b[i].mem, 0));
			printf("buf%d imported into Vulkan (memory type %u, req size %llu)\n", i, type,
			       (unsigned long long)mr.size);
		}
		VkImageViewCreateInfo vci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = b[i].img,
			.viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_B8G8R8A8_UNORM,
			.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
		CHECK(vkCreateImageView(dev, &vci, NULL, &b[i].view));
	}

	VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = 0 };
	VkCommandPool pool; CHECK(vkCreateCommandPool(dev, &cpci, NULL, &pool));
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
	VkCommandBuffer cb; CHECK(vkAllocateCommandBuffers(dev, &cbai, &cb));
	VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	VkFence fence; CHECK(vkCreateFence(dev, &fci, NULL, &fence));

	drmEventContext ev = { .version = 2, .page_flip_handler = flip_handler };
	/* ZC_AREA=WxH: render only that area (separates bandwidth from submit/wait latency);
	 * ZC_NOFLIP=1: no KMS at all (runs next to a running X server) */
	uint32_t RW = W, RH = H;
	if (getenv("ZC_AREA")) sscanf(getenv("ZC_AREA"), "%ux%u", &RW, &RH);
	int noflip = getenv("ZC_NOFLIP") != NULL;
	double t0 = now(), gpu_t = 0;
	struct rusage ru0; getrusage(RUSAGE_SELF, &ru0);
	for (int f = 0; f < frames; f++) {
		struct buf *t = &b[f % NBUF];
		double g0 = now();
		VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
						.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
		CHECK(vkResetCommandBuffer(cb, 0));
		CHECK(vkBeginCommandBuffer(cb, &bi));
		VkImageMemoryBarrier2 to = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
			.srcStageMask = VK_PIPELINE_STAGE_2_NONE, .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT, .dstQueueFamilyIndex = 0,
			.image = t->img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
		VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1,
					.pImageMemoryBarriers = &to };
		vkCmdPipelineBarrier2(cb, &di);
		float ph = (f % 240) / 240.0f;
		VkRenderingAttachmentInfo att = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
			.imageView = t->view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.clearValue.color.float32 = { 0.05f, 0.10f + 0.3f * ph, 0.25f, 1.0f } };
		VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { RW, RH } },
				       .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att };
		vkCmdBeginRendering(cb, &ri);
		/* moving vertical bar and a bouncing square: drawn by the GPU, no shaders needed */
		VkClearAttachment ca[2] = {
			{ VK_IMAGE_ASPECT_COLOR_BIT, 0, .clearValue.color.float32 = { 1.0f, 0.55f, 0.1f, 1.0f } },
			{ VK_IMAGE_ASPECT_COLOR_BIT, 0, .clearValue.color.float32 = { 0.9f, 0.9f, 0.95f, 1.0f } } };
		uint32_t bx = (uint32_t)((W - 120) * ((f * 7) % 1000) / 1000.0);
		uint32_t sy = (uint32_t)((H - 400) * (0.5 + 0.5 * __builtin_sin(f * 0.05)));
		VkClearRect cr[2] = { { { { (int32_t)bx, 0 }, { 120, H } }, 0, 1 },
				      { { { (int32_t)(W / 2 - 200), (int32_t)sy }, { 400, 400 } }, 0, 1 } };
		if (RW == W && RH == H) {
			vkCmdClearAttachments(cb, 1, &ca[0], 1, &cr[0]);
			vkCmdClearAttachments(cb, 1, &ca[1], 1, &cr[1]);
		}
		vkCmdEndRendering(cb);
		VkImageMemoryBarrier2 back = to;
		back.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
		back.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		back.dstStageMask = VK_PIPELINE_STAGE_2_NONE; back.dstAccessMask = 0;
		back.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; back.newLayout = VK_IMAGE_LAYOUT_GENERAL;
		back.srcQueueFamilyIndex = 0; back.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
		di.pImageMemoryBarriers = &back;
		vkCmdPipelineBarrier2(cb, &di);
		CHECK(vkEndCommandBuffer(cb));
		VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
		CHECK(vkQueueSubmit(q, 1, &si, fence));
		CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
		CHECK(vkResetFences(dev, 1, &fence));
		gpu_t += now() - g0;

		if (noflip) continue;
		if (f == 0) {
			if (drmModeSetCrtc(fd, crtc, t->fb, 0, 0, &conn->connector_id, 1, &mode)) {
				perror("SetCrtc"); return 1;
			}
			continue;
		}
		flip_pending = 1;
		if (drmModePageFlip(fd, crtc, t->fb, DRM_MODE_PAGE_FLIP_EVENT, NULL)) { perror("PageFlip"); return 1; }
		while (flip_pending) {
			struct pollfd p = { .fd = fd, .events = POLLIN };
			if (poll(&p, 1, 1000) <= 0) { fprintf(stderr, "flip timeout at frame %d\n", f); return 1; }
			drmHandleEvent(fd, &ev);
		}
	}
	double dt = now() - t0;
	struct rusage ru1; getrusage(RUSAGE_SELF, &ru1);
	double cpu = (ru1.ru_utime.tv_sec - ru0.ru_utime.tv_sec) + (ru1.ru_stime.tv_sec - ru0.ru_stime.tv_sec) +
		     ((ru1.ru_utime.tv_usec - ru0.ru_utime.tv_usec) + (ru1.ru_stime.tv_usec - ru0.ru_stime.tv_usec)) / 1e6;
	/* read back the last frame through the KMS dumb mapping: the scanout memory itself */
	{
		int lf = frames - 1;
		struct buf *t = &b[lf % NBUF];
		struct drm_mode_map_dumb md = { .handle = t->handle };
		uint8_t *px;
		if (heap) px = mmap(NULL, t->size, PROT_READ, MAP_SHARED, t->fd, 0);
		else { drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &md);
		       px = mmap(NULL, t->size, PROT_READ, MAP_SHARED, fd, md.offset); }
		if (px == MAP_FAILED) { perror("mmap readback"); return 1; }
		uint32_t bx = (uint32_t)((W - 120) * ((lf * 7) % 1000) / 1000.0);
		uint32_t sy = (uint32_t)((H - 400) * (0.5 + 0.5 * __builtin_sin(lf * 0.05)));
		struct { const char *what; uint32_t x, y; } pt[] = {
			{ "bar", bx + 60, 10 }, { "square", W / 2, sy + 200 }, { "background", bx > W / 2 ? 10 : W - 10, H - 10 } };
		for (int i = 0; i < 3; i++) {
			uint32_t v = *(uint32_t *)(px + pt[i].y * t->pitch + pt[i].x * 4);
			printf("readback %-10s (%4u,%4u) = 0x%08x (R %u G %u B %u)\n", pt[i].what, pt[i].x, pt[i].y, v,
			       (v >> 16) & 255, (v >> 8) & 255, v & 255);
		}
		munmap(px, t->size);
	}
	printf("%d frames in %.2f s = %.1f fps (vsync-paced page flips), GPU frame (record+submit+wait) %.2f ms, "
	       "CPU %.1f %% of one core\n", frames, dt, frames / dt, 1000 * gpu_t / frames, 100 * cpu / dt);
	return 0;
}

// GPU memory bandwidth test (Vulkan compute + vkCmdCopyBuffer), timed with GPU timestamps.
// Tests every memory type usable for storage buffers (or BW_MEMTYPE=<index>), buffer size BW_MB (default 256).
// Reported GB/s = bytes moved / GPU time (copy counts read + write), best and median of BW_RUNS (default 10)
// after 3 warm-up runs.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "bw_read.h"
#include "bw_write.h"
#include "bw_copy.h"

#define CK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "%s:%d %s -> %d\n", __FILE__, __LINE__, #x, r_); exit(1); } } while (0)

static VkDevice dev;
static VkPhysicalDeviceMemoryProperties mp;

static int cmp_d(const void *a, const void *b)
{
   double x = *(const double *)a, y = *(const double *)b;
   return x < y ? -1 : x > y;
}

static VkShaderModule shader(const uint32_t *code, size_t size)
{
   VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code };
   VkShaderModule m;
   CK(vkCreateShaderModule(dev, &ci, NULL, &m));
   return m;
}

static void flags_str(VkMemoryPropertyFlags f, char *s)
{
   s[0] = 0;
   if (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) strcat(s, "DEVICE_LOCAL ");
   if (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) strcat(s, "HOST_VISIBLE ");
   if (f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) strcat(s, "HOST_COHERENT ");
   if (f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) strcat(s, "HOST_CACHED ");
   if (f & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) strcat(s, "LAZY ");
}

int main(void)
{
   const uint64_t size = (uint64_t)(getenv("BW_MB") ? atoi(getenv("BW_MB")) : 256) << 20;
   const int runs = getenv("BW_RUNS") ? atoi(getenv("BW_RUNS")) : 10;
   const int only_type = getenv("BW_MEMTYPE") ? atoi(getenv("BW_MEMTYPE")) : -1;
   const uint32_t groups = getenv("BW_GROUPS") ? atoi(getenv("BW_GROUPS")) : 4096;
   const uint32_t n = size / 16; // uvec4 elements

   VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1 };
   VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
   VkInstance inst;
   CK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t npd = 1;
   VkPhysicalDevice pd;
   vkEnumeratePhysicalDevices(inst, &npd, &pd);
   if (!npd) { fprintf(stderr, "no device\n"); return 1; }
   VkPhysicalDeviceProperties props;
   vkGetPhysicalDeviceProperties(pd, &props);
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);

   uint32_t nq = 0;
   vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, NULL);
   VkQueueFamilyProperties qf[8];
   if (nq > 8) nq = 8;
   vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, qf);
   uint32_t qfi = 0;
   while (qfi < nq && !(qf[qfi].queueFlags & VK_QUEUE_COMPUTE_BIT)) qfi++;
   if (qfi == nq || !qf[qfi].timestampValidBits) { fprintf(stderr, "no compute queue with timestamps\n"); return 1; }
   printf("%s, %s, timestampPeriod %.3f ns, %u valid bits, buffers %llu MiB, %u groups x 256\n",
          props.deviceName, getenv("PANVK_KBASE_DMA_HEAP") ? "native kbase BOs" : "dma-heap BOs",
          props.limits.timestampPeriod, qf[qfi].timestampValidBits, (unsigned long long)(size >> 20), groups);

   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qfi,
                                   .queueCount = 1, .pQueuePriorities = &prio };
   VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
   CK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, qfi, 0, &q);

   // pipelines
   VkDescriptorSetLayoutBinding b[2] = {
      { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
      { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
   };
   VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &dlci, NULL, &dsl));
   VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 8 };
   VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                       .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &plci, NULL, &pl));
   const uint32_t *codes[3] = { bw_read_spv, bw_write_spv, bw_copy_spv };
   const size_t sizes[3] = { sizeof(bw_read_spv), sizeof(bw_write_spv), sizeof(bw_copy_spv) };
   VkPipeline pipe[3];
   for (int i = 0; i < 3; i++) {
      VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
         .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                    .module = shader(codes[i], sizes[i]), .pName = "main" },
         .layout = pl };
      CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe[i]));
   }

   VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = qfi };
   VkCommandPool pool;
   CK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
   VkCommandBufferAllocateInfo cbai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
   VkCommandBuffer cb;
   CK(vkAllocateCommandBuffers(dev, &cbai, &cb));
   VkQueryPoolCreateInfo qpci = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
   VkQueryPool qp;
   CK(vkCreateQueryPool(dev, &qpci, NULL, &qp));
   VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   VkFence fence;
   CK(vkCreateFence(dev, &fci, NULL, &fence));
   VkDescriptorPoolSize dps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 };
   VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps };
   VkDescriptorPool dp;
   CK(vkCreateDescriptorPool(dev, &dpci, NULL, &dp));

   VkBufferCreateInfo bci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };

   for (uint32_t t = 0; t < mp.memoryTypeCount; t++) {
      if (only_type >= 0 && (int)t != only_type)
         continue;
      VkBuffer buf[2];
      VkDeviceMemory mem[2];
      VkMemoryRequirements mr;
      CK(vkCreateBuffer(dev, &bci, NULL, &buf[0]));
      vkGetBufferMemoryRequirements(dev, buf[0], &mr);
      char fs[128];
      flags_str(mp.memoryTypes[t].propertyFlags, fs);
      if (!(mr.memoryTypeBits & (1u << t))) {
         vkDestroyBuffer(dev, buf[0], NULL);
         continue;
      }
      CK(vkCreateBuffer(dev, &bci, NULL, &buf[1]));
      int ok = 1;
      for (int i = 0; i < 2; i++) {
         VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = t };
         if (vkAllocateMemory(dev, &mai, NULL, &mem[i]) != VK_SUCCESS) { ok = 0; break; }
         CK(vkBindBufferMemory(dev, buf[i], mem[i], 0));
      }
      if (!ok) { printf("memory type %u (%s): allocation failed\n", t, fs); continue; }
      printf("memory type %u (heap %u): %s\n", t, mp.memoryTypes[t].heapIndex, fs);

      VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                           .descriptorSetCount = 1, .pSetLayouts = &dsl };
      VkDescriptorSet ds;
      CK(vkAllocateDescriptorSets(dev, &dsai, &ds));
      VkDescriptorBufferInfo dbi[2] = { { buf[0], 0, size }, { buf[1], 0, size } };
      VkWriteDescriptorSet w[2] = {
         { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
         { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 1, .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] },
      };
      vkUpdateDescriptorSets(dev, 2, w, 0, NULL);

      // tests 0..2: compute shaders, 3: vkCmdCopyBuffer, 4: vkCmdFillBuffer
      const char *tn[5] = { "read  (shader)", "write (shader)", "copy  (shader)", "copy  (vkCmdCopyBuffer)",
                            "write (vkCmdFillBuffer)" };
      const double bytes[5] = { size, size, 2.0 * size, 2.0 * size, size };
      for (int test = 0; test < 5; test++) {
         double gbs[64];
         int nr = runs > 64 ? 64 : runs;
         for (int r = -3; r < nr; r++) {
            VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                              .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
            CK(vkBeginCommandBuffer(cb, &cbbi));
            if (r == -3 && test == 0) { // initialise the source once per memory type
               vkCmdFillBuffer(cb, buf[0], 0, size, 0x12345678);
               VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                      .dstAccessMask = VK_ACCESS_SHADER_READ_BIT };
               vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb,
                                    0, NULL, 0, NULL);
            }
            vkCmdResetQueryPool(cb, qp, 0, 2);
            vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qp, 0);
            if (test < 3) {
               uint32_t pc[2] = { n, 0 };
               vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[test]);
               vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
               vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
               vkCmdDispatch(cb, groups, 1, 1);
            } else if (test == 3) {
               VkBufferCopy bc = { 0, 0, size };
               vkCmdCopyBuffer(cb, buf[0], buf[1], 1, &bc);
            } else {
               vkCmdFillBuffer(cb, buf[1], 0, size, 0xdeadbeef);
            }
            vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
            CK(vkEndCommandBuffer(cb));
            VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
            CK(vkQueueSubmit(q, 1, &si, fence));
            CK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 10ull * 1000 * 1000 * 1000));
            CK(vkResetFences(dev, 1, &fence));
            uint64_t ts[2];
            CK(vkGetQueryPoolResults(dev, qp, 0, 2, sizeof(ts), ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
            double ns = (double)(ts[1] - ts[0]) * props.limits.timestampPeriod;
            if (r >= 0)
               gbs[r] = bytes[test] / ns; // bytes per ns = GB/s
         }
         qsort(gbs, nr, sizeof(double), cmp_d);
         printf("  %-24s best %6.2f GB/s  median %6.2f GB/s  (%.2f ms)\n", tn[test], gbs[nr - 1], gbs[nr / 2],
                bytes[test] / gbs[nr / 2] / 1e6);
      }
      vkFreeDescriptorSets(dev, dp, 1, &ds);
      for (int i = 0; i < 2; i++) {
         vkDestroyBuffer(dev, buf[i], NULL);
         vkFreeMemory(dev, mem[i], NULL);
      }
   }
   vkDeviceWaitIdle(dev);
   vkDestroyDevice(dev, NULL);
   vkDestroyInstance(inst, NULL);
   return 0;
}

#include <algorithm>
#include <iomanip>
#include <optional>
#include <sstream>

#include "../util/util_bit.h"

#include "dxvk_device.h"
#include "dxvk_memory.h"
#include "dxvk_sparse.h"

namespace dxvk {

  DxvkResourceAllocationList::iterator& DxvkResourceAllocationList::iterator::operator ++ () {
    m_entry = m_entry->m_nextInChunk;
    return *this;
  }


  DxvkResourceAllocationList::iterator DxvkResourceAllocationList::iterator::operator ++ (int) {
    iterator retval = *this;
    m_entry = m_entry->m_nextInChunk;
    return retval;
  }


  void DxvkResourceAllocationList::add(DxvkResourceAllocation* allocation) {
    allocation->m_nextInChunk = m_head;

    if (m_head)
      m_head->m_prevInChunk = allocation;

    m_head = allocation;
  }


  void DxvkResourceAllocationList::remove(DxvkResourceAllocation* allocation) {
    if (allocation->m_nextInChunk)
      allocation->m_nextInChunk->m_prevInChunk = allocation->m_prevInChunk;

    if (allocation->m_prevInChunk)
      allocation->m_prevInChunk->m_nextInChunk = allocation->m_nextInChunk;
    else if (m_head == allocation)
      m_head = allocation->m_nextInChunk;

    allocation->m_prevInChunk = nullptr;
    allocation->m_nextInChunk = nullptr;
  }




  DxvkResourceBufferViewMap::DxvkResourceBufferViewMap(
          DxvkMemoryAllocator*        allocator,
          VkBuffer                    buffer,
          VkDeviceAddress             va)
  : m_device(allocator->device()), m_buffer(buffer), m_va(va) {

  }


  DxvkResourceBufferViewMap::~DxvkResourceBufferViewMap() {
    auto vk = m_device->vkd();

    for (const auto& view : m_views) {
      if (view.first.format)
        vk->vkDestroyBufferView(vk->device(), view.second.legacy.bufferView, nullptr);
    }
  }


  const DxvkDescriptor* DxvkResourceBufferViewMap::createBufferView(
    const DxvkBufferViewKey&          key,
          VkDeviceSize                baseOffset) {
    std::lock_guard lock(m_mutex);

    auto entry = m_views.find(key);

    if (entry != m_views.end())
      return &entry->second;

    auto vk = m_device->vkd();

    auto& descriptor = m_views.emplace(std::piecewise_construct,
      std::tuple(key), std::tuple()).first->second;

    if (key.format) {
      if (m_device->canUseDescriptorHeap()) {
        VkHostAddressRangeEXT hostAddress = descriptor.getHostAddressRange();

        VkTexelBufferDescriptorInfoEXT bufferInfo = { VK_STRUCTURE_TYPE_TEXEL_BUFFER_DESCRIPTOR_INFO_EXT };
        bufferInfo.format = key.format;
        bufferInfo.addressRange.address = m_va + key.offset;
        bufferInfo.addressRange.size = key.size;

        VkResourceDescriptorInfoEXT info = { VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
        info.type = (key.usage == VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT)
          ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
          : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
        info.data.pTexelBuffer = &bufferInfo;

        VkResult vr = vk->vkWriteResourceDescriptorsEXT(vk->device(), 1u, &info, &hostAddress);

        if (vr != VK_SUCCESS)
          throw DxvkError(str::format("Failed to write Vulkan buffer view descriptor: ", vr));
      } else if (m_device->canUseDescriptorBuffer()) {
        VkDescriptorAddressInfoEXT bufferInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT };
        bufferInfo.address = m_va + key.offset;
        bufferInfo.range = key.size;
        bufferInfo.format = key.format;

        VkDescriptorGetInfoEXT info = { VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT };

        if (key.usage == VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT) {
          info.type = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;;
          info.data.pStorageTexelBuffer = &bufferInfo;
        } else {
          info.type = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;;
          info.data.pUniformTexelBuffer = &bufferInfo;
        }

        vk->vkGetDescriptorEXT(vk->device(), &info,
          m_device->getDescriptorProperties().getDescriptorTypeInfo(info.type).size,
          descriptor.descriptor.data());
      } else {
        VkBufferUsageFlags2CreateInfoKHR flags = { VK_STRUCTURE_TYPE_BUFFER_USAGE_FLAGS_2_CREATE_INFO_KHR };
        flags.usage = key.usage;

        VkBufferViewCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, &flags };
        info.buffer = m_buffer;
        info.format = key.format;
        info.offset = key.offset + baseOffset;
        info.range = key.size;

        VkResult vr = vk->vkCreateBufferView(
          vk->device(), &info, nullptr, &descriptor.legacy.bufferView);

        if (vr != VK_SUCCESS) {
          throw DxvkError(str::format("Failed to create Vulkan buffer view: ", vr,
            "\n   usage:  0x", std::hex, key.usage,
            "\n   format: ", key.format,
            "\n   offset: ", std::dec, key.offset,
            "\n   size:   ", std::dec, key.size));
        }
      }
    } else {
      auto& bufferInfo = descriptor.legacy.buffer;
      bufferInfo.buffer = m_buffer;
      bufferInfo.offset = key.offset + baseOffset;
      bufferInfo.range = key.size;

      if (m_device->canUseDescriptorHeap()) {
        VkHostAddressRangeEXT hostAddress = descriptor.getHostAddressRange();

        VkDeviceAddressRangeEXT bufferRange = { };
        bufferRange.address = m_va + key.offset;
        bufferRange.size = key.size;

        VkResourceDescriptorInfoEXT info = { VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
        info.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        info.data.pAddressRange = &bufferRange;

        VkResult vr = vk->vkWriteResourceDescriptorsEXT(vk->device(), 1u, &info, &hostAddress);

        if (vr != VK_SUCCESS)
          throw DxvkError(str::format("Failed to write Vulkan buffer descriptor: ", vr));
      } else if (m_device->canUseDescriptorBuffer()) {
        VkDescriptorAddressInfoEXT bufferInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT };
        bufferInfo.address = m_va + key.offset;
        bufferInfo.range = key.size;

        VkDescriptorGetInfoEXT info = { VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT };
        info.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        info.data.pStorageBuffer = &bufferInfo;

        vk->vkGetDescriptorEXT(vk->device(), &info,
          m_device->getDescriptorProperties().getDescriptorTypeInfo(info.type).size,
          descriptor.descriptor.data());
      }
    }

    return &descriptor;
  }




  DxvkResourceImageViewMap::DxvkResourceImageViewMap(
          DxvkMemoryAllocator*        allocator,
          VkImage                     image)
  : m_device(allocator->device()), m_image(image) {

  }


  DxvkResourceImageViewMap::~DxvkResourceImageViewMap() {
    auto vk = m_device->vkd();

    for (const auto& view : m_views)
      vk->vkDestroyImageView(vk->device(), view.second.legacy.image.imageView, nullptr);
  }


  const DxvkDescriptor* DxvkResourceImageViewMap::createImageView(
    const DxvkImageViewKey&           key) {
    std::lock_guard lock(m_mutex);

    auto entry = m_views.find(key);

    if (entry != m_views.end())
      return &entry->second;

    auto vk = m_device->vkd();

    auto& descriptor = m_views.emplace(std::piecewise_construct,
      std::tuple(key), std::tuple()).first->second;

    VkImageUsageFlags renderTargetUsage = key.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    VkImageUsageFlags shaderResourceUsage = key.usage & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT);

    VkImageViewUsageCreateInfo usage = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO };
    usage.usage = key.usage;

    VkImageViewCreateInfo viewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &usage };
    viewInfo.image = m_image;
    viewInfo.viewType = key.viewType;
    viewInfo.format = key.format;
    viewInfo.components = key.unpackSwizzle();
    viewInfo.subresourceRange.aspectMask = key.aspects;
    viewInfo.subresourceRange.baseMipLevel = key.mipIndex;
    viewInfo.subresourceRange.levelCount = key.mipCount;
    viewInfo.subresourceRange.baseArrayLayer = key.layerIndex;
    viewInfo.subresourceRange.layerCount = key.layerCount;

    if (renderTargetUsage || !m_device->canUseDescriptorHeap() || m_device->hasCudaInterop()) {
      descriptor.legacy.image.imageLayout = key.layout;

      VkResult vr = vk->vkCreateImageView(
        vk->device(), &viewInfo, nullptr, &descriptor.legacy.image.imageView);

      // Not fatal on descriptor heap path
      if (vr && (renderTargetUsage || !m_device->canUseDescriptorHeap()))
        throw DxvkError(str::format("Failed to create image view: ", vr));

      if (vr)
        Logger::warn(str::format("Failed to create legacy image view: ", vr));
    }

    if (shaderResourceUsage && m_device->canUseDescriptorHeap()) {
      VkHostAddressRangeEXT hostAddress = descriptor.getHostAddressRange();

      VkImageDescriptorInfoEXT imageInfo = { VK_STRUCTURE_TYPE_IMAGE_DESCRIPTOR_INFO_EXT };
      imageInfo.pView = &viewInfo;
      imageInfo.layout = key.layout;

      VkResourceDescriptorInfoEXT info = { VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
      info.data.pImage = &imageInfo;

      if (key.usage & VK_IMAGE_USAGE_STORAGE_BIT)
        info.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
      else if (key.usage & VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)
        info.type = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
      else
        info.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;

      VkResult vr = vk->vkWriteResourceDescriptorsEXT(vk->device(), 1u, &info, &hostAddress);

      if (vr != VK_SUCCESS)
        throw DxvkError(str::format("Failed to write Vulkan image view descriptor: ", vr));
    } else if (m_device->canUseDescriptorBuffer() && shaderResourceUsage) {
      VkDescriptorGetInfoEXT info = { VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT };

      if (shaderResourceUsage & VK_IMAGE_USAGE_STORAGE_BIT) {
        info.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        info.data.pStorageImage = &descriptor.legacy.image;
      } else if (shaderResourceUsage & VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) {
        info.type = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
        info.data.pInputAttachmentImage = &descriptor.legacy.image;
      } else {
        info.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        info.data.pSampledImage = &descriptor.legacy.image;
      }

      vk->vkGetDescriptorEXT(vk->device(), &info,
        m_device->getDescriptorProperties().getDescriptorTypeInfo(info.type).size,
        descriptor.descriptor.data());
    }

    return &descriptor;
  }




  DxvkResourceAllocation::~DxvkResourceAllocation() {
    if (unlikely(m_kmtLocal)) {
      D3DKMT_DESTROYALLOCATION destroy = { };
      destroy.hDevice = m_allocator->device()->kmtLocal();
      destroy.hResource = m_kmtLocal;
      D3DKMTDestroyAllocation(&destroy);
    }

    if (m_buffer) {
      if (unlikely(m_bufferViews))
        delete m_bufferViews;

      if (unlikely(m_flags.test(DxvkAllocationFlag::OwnsBuffer))) {
        auto vk = m_allocator->device()->vkd();
        vk->vkDestroyBuffer(vk->device(), m_buffer, nullptr);
      }
    }

    if (m_image) {
      if (likely(m_imageViews))
        delete m_imageViews;

      if (likely(m_flags.test(DxvkAllocationFlag::OwnsImage))) {
        auto vk = m_allocator->device()->vkd();
        vk->vkDestroyImage(vk->device(), m_image, nullptr);
      }
    }

    if (unlikely(m_flags.test(DxvkAllocationFlag::OwnsMemory))) {
      auto vk = m_allocator->device()->vkd();
      vk->vkFreeMemory(vk->device(), m_memory, nullptr);

      if (unlikely(m_sparsePageTable))
        delete m_sparsePageTable;
    }
  }


  const DxvkDescriptor* DxvkResourceAllocation::createBufferView(
    const DxvkBufferViewKey&          key) {
    if (unlikely(!m_bufferViews))
      m_bufferViews = new DxvkResourceBufferViewMap(m_allocator, m_buffer, m_bufferAddress);

    return m_bufferViews->createBufferView(key, m_bufferOffset);
  }


  const DxvkDescriptor* DxvkResourceAllocation::createImageView(
    const DxvkImageViewKey&           key) {
    if (unlikely(!m_imageViews))
      m_imageViews = new DxvkResourceImageViewMap(m_allocator, m_image);

    return m_imageViews->createImageView(key);
  }


  void DxvkResourceAllocation::initKmtHandles(VkExternalMemoryHandleTypeFlagBits handleType, HANDLE importHandle) {
#ifdef _WIN32
    auto device = m_allocator->device();
    auto vk = device->vkd();

    VkMemoryGetWin32HandleInfoKHR handleInfo = { VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR };
    handleInfo.handleType = handleType;
    handleInfo.memory = m_memory;

    D3DDDI_OPENALLOCATIONINFO2 alloc = { };
    HANDLE sharedHandle = INVALID_HANDLE_VALUE;

    /* Memory imported from an NT handle has nothing to export: use the imported handle */
    bool ntImport = importHandle && !(handleType & (VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT_BIT
                                                  | VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT));

    if (ntImport && !DuplicateHandle(GetCurrentProcess(), importHandle, GetCurrentProcess(), &sharedHandle, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
      Logger::warn("DxvkMemoryAllocator::createImageResource: Failed to duplicate imported handle");
    } else if (!ntImport && vk->vkGetMemoryWin32HandleKHR(vk->device(), &handleInfo, &sharedHandle) != VK_SUCCESS) {
      Logger::warn("DxvkMemoryAllocator::createImageResource: Failed to get shared handle for memory");
    } else if (handleInfo.handleType & VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT_BIT) {
      D3DKMT_OPENRESOURCE open = { };
      open.hDevice = device->kmtLocal();
      open.hGlobalShare = HandleToUlong(sharedHandle);
      open.NumAllocations = 1;
      open.pOpenAllocationInfo2 = &alloc;

      if (D3DKMTOpenResource2(&open)) {
        Logger::warn("DxvkMemoryAllocator::createImageResource: Failed to open shared D3DKMT handle");
      } else {
        m_kmtLocal = open.hResource;
        m_kmtGlobal = open.hGlobalShare;
      }
    } else {
      D3DKMT_OPENRESOURCEFROMNTHANDLE open = { };
      char dummy;

      open.hDevice = device->kmtLocal();
      open.hNtHandle = sharedHandle;
      open.NumAllocations = 1;
      open.pOpenAllocationInfo2 = &alloc;
      open.pPrivateRuntimeData = &dummy;
      open.PrivateRuntimeDataSize = 0;
      open.pTotalPrivateDriverDataBuffer = &dummy;
      open.TotalPrivateDriverDataBufferSize = 0;

      if (D3DKMTOpenResourceFromNtHandle(&open)) {
        Logger::warn("DxvkMemoryAllocator::createImageResource: Failed to open shared NT handle");
      } else {
        m_kmtLocal = open.hResource;

        if (open.hKeyedMutex) {
          Logger::warn(str::format("DxvkMemoryAllocator::createImageResource: Unexpected bundled keyed mutex"));
          D3DKMT_DESTROYKEYEDMUTEX destroy_mutex = { };
          destroy_mutex.hKeyedMutex = open.hKeyedMutex;
          D3DKMTDestroyKeyedMutex(&destroy_mutex);
        }
        if (open.hSyncObject) {
          Logger::warn(str::format("DxvkMemoryAllocator::createImageResource: Unexpected bundled sync object"));
          D3DKMT_DESTROYSYNCHRONIZATIONOBJECT destroy_sync = { };
          destroy_sync.hSyncObject = open.hSyncObject;
          D3DKMTDestroySynchronizationObject(&destroy_sync);
        }
      }
      CloseHandle(sharedHandle);
    }
#else
    Logger::warn("DxvkResourceAllocation::initKmtHandles: Not implemented on this platform");
#endif
  }


  void DxvkResourceAllocation::destroyBufferViews() {
    if (m_bufferViews) {
      delete m_bufferViews;
      m_bufferViews = nullptr;
    }
  }




  DxvkResourceAllocationPool::DxvkResourceAllocationPool() {

  }


  DxvkResourceAllocationPool::~DxvkResourceAllocationPool() {
    auto list = m_next;

    while (list) {
      auto next = list->next;
      list->~StorageList();
      list = next;
    }
  }


  void DxvkResourceAllocationPool::createPool() {
    auto pool = std::make_unique<StoragePool>();
    pool->next = std::move(m_pool);

    for (size_t i = 0; i < pool->objects.size(); i++)
      m_next = new (pool->objects[i].data) StorageList(m_next);

    m_pool = std::move(pool);
  }




  DxvkResourceAllocation* DxvkLocalAllocationCache::allocateFromCache(
          VkDeviceSize                size) {
    uint32_t poolIndex = computePoolIndex(size);
    DxvkResourceAllocation* allocation = m_pools[poolIndex];

    if (!allocation)
      return nullptr;

    m_pools[poolIndex] = allocation->m_nextCached;
    allocation->m_nextCached = nullptr;
    return allocation;
  }


  DxvkResourceAllocation* DxvkLocalAllocationCache::assignCache(
          VkDeviceSize                size,
          DxvkResourceAllocation*     allocation) {
    uint32_t poolIndex = computePoolIndex(size);
    return std::exchange(m_pools[poolIndex], allocation);
  }


  void DxvkLocalAllocationCache::freeCache() {
    if (m_allocator)
      m_allocator->freeLocalCache(this);
  }


  uint32_t DxvkLocalAllocationCache::computePreferredAllocationCount(
          VkDeviceSize                size) {
    uint32_t poolIndex = computePoolIndex(size);
    uint32_t count = (PoolCapacityInBytes / MinSize) >> poolIndex;

    return std::max(count, 1u);
  }


  uint32_t DxvkLocalAllocationCache::computePoolIndex(
          VkDeviceSize                size) {
    return 64u - bit::lzcnt((std::max(size, MinSize) - 1u) / MinSize);
  }


  VkDeviceSize DxvkLocalAllocationCache::computeAllocationSize(
          uint32_t                    index) {
    return MinSize << index;
  }




  DxvkSharedAllocationCache::DxvkSharedAllocationCache(
          DxvkMemoryAllocator*        allocator)
  : m_allocator(allocator) {
    for (uint32_t i = 0; i < m_pools.size(); i++) {
      VkDeviceSize size = DxvkLocalAllocationCache::computeAllocationSize(i);
      m_freeLists[i].capacity = DxvkLocalAllocationCache::computePreferredAllocationCount(size);
    }

    // Initialize unallocated list of lists
    for (uint32_t i = 0u; i < m_lists.size() - 1u; i++)
      m_lists[i].next = i + 1;

    m_nextList = 0;
  }


  DxvkSharedAllocationCache::~DxvkSharedAllocationCache() {
    for (const auto& freeList : m_freeLists)
      m_allocator->freeCachedAllocations(freeList.head);

    for (const auto& list : m_lists)
      m_allocator->freeCachedAllocations(list.head);
  }


  DxvkResourceAllocation* DxvkSharedAllocationCache::getAllocationList(
          VkDeviceSize                allocationSize) {
    uint32_t poolIndex = DxvkLocalAllocationCache::computePoolIndex(allocationSize);

    // If there's a list ready for us, take the whole thing
    std::unique_lock poolLock(m_poolMutex);
    m_numRequests += 1u;

    auto& pool = m_pools[poolIndex];
    int32_t listIndex = pool.listIndex;

    if (listIndex < 0) {
      m_numMisses += 1u;
      return nullptr;
    }

    if (!(--pool.listCount))
      pool.drainTime = high_resolution_clock::now();

    // Extract allocations and mark list as free
    DxvkResourceAllocation* allocation = m_lists[listIndex].head;
    pool.listIndex = m_lists[listIndex].next;

    m_lists[listIndex].head = nullptr;
    m_lists[listIndex].next = m_nextList;

    m_nextList = listIndex;

    m_cacheSize -= PoolCapacityInBytes;
    return allocation;
  }


  DxvkResourceAllocation* DxvkSharedAllocationCache::freeAllocation(
          DxvkResourceAllocation*     allocation) {
    uint32_t poolIndex = DxvkLocalAllocationCache::computePoolIndex(allocation->m_size);

    { std::unique_lock freeLock(m_freeMutex);
      auto& list = m_freeLists[poolIndex];

      allocation->m_nextCached = list.head;
      list.head = allocation;

      if (++list.size < list.capacity)
        return nullptr;

      // Free list is full, try to add it to the list array
      // so that subsequent allocations can use it.
      list.head = nullptr;
      list.size = 0u;
    }

    // Add free list to the pool if possible.
    { std::unique_lock poolLock(m_poolMutex);
      auto& pool = m_pools[poolIndex];

      if (unlikely(m_nextList < 0)) {
        // Cache is currently full, see if we can steal a list from
        // the largest pool. This automatically balances pool sizes
        // under cache pressure.
        uint32_t largestPoolIndex = 0;

        for (uint32_t i = 1; i < PoolCount; i++) {
          if (m_pools[i].listCount > m_pools[largestPoolIndex].listCount)
            largestPoolIndex = i;
        }

        // If the current pool is already (one of) the largest, give up
        // and free the entire list to avoid pools playing ping-pong.
        if (m_pools[largestPoolIndex].listCount == pool.listCount)
          return allocation;

        // Move first list of largest pool to current pool and free any
        // allocations associated with it.
        auto& largestPool = m_pools[largestPoolIndex];
        int32_t listIndex = largestPool.listIndex;

        DxvkResourceAllocation* result = m_lists[listIndex].head;
        largestPool.listIndex = m_lists[listIndex].next;
        largestPool.listCount -= 1u;

        m_lists[listIndex].head = allocation;
        m_lists[listIndex].next = pool.listIndex;

        pool.listIndex = listIndex;
        pool.listCount += 1u;
        return result;
      } else {
        // Otherwise, allocate a fresh list and assign it to the pool
        int32_t listIndex = m_nextList;
        m_nextList = m_lists[listIndex].next;

        m_lists[listIndex].head = allocation;
        m_lists[listIndex].next = pool.listIndex;

        pool.listIndex = listIndex;
        pool.listCount += 1u;

        if ((m_cacheSize += PoolCapacityInBytes) > m_maxCacheSize)
          m_maxCacheSize = m_cacheSize;

        return nullptr;
      }
    }
  }


  DxvkSharedAllocationCacheStats DxvkSharedAllocationCache::getStats() {
    std::unique_lock poolLock(m_poolMutex);

    DxvkSharedAllocationCacheStats result = { };
    result.requestCount = m_numRequests;
    result.missCount = m_numMisses;
    result.size = m_maxCacheSize;

    m_numRequests = 0u;
    m_numMisses = 0u;
    m_maxCacheSize = 0u;
    return result;
  }


  void DxvkSharedAllocationCache::cleanupUnusedFromLockedAllocator(
          high_resolution_clock::time_point time) {
    std::unique_lock poolLock(m_poolMutex);

    for (auto& pool : m_pools) {
      int32_t listIndex = pool.listIndex;

      if (listIndex < 0)
        continue;

      if (time - pool.drainTime >= std::chrono::seconds(1u)) {
        m_allocator->freeCachedAllocationsLocked(m_lists[listIndex].head);

        pool.listIndex = m_lists[listIndex].next;
        pool.listCount -= 1u;
        pool.drainTime = time;

        m_lists[listIndex].head = nullptr;
        m_lists[listIndex].next = m_nextList;

        m_nextList = listIndex;

        m_cacheSize -= PoolCapacityInBytes;
      }
    }
  }




  DxvkRelocationList::DxvkRelocationList() {

  }


  DxvkRelocationList::~DxvkRelocationList() {

  }


  std::vector<DxvkRelocationEntry> DxvkRelocationList::poll(
          uint32_t                    count,
          VkDeviceSize                size) {
    std::lock_guard lock(m_mutex);

    std::vector<DxvkRelocationEntry> result;
    count = std::min(count, uint32_t(m_entries.size()));

    if (!count)
      return result;

    result.reserve(count);

    VkDeviceSize totalSize = 0u;

    for (uint32_t i = 0; i < count; i++) {
      // Keep traversing keys in ascending order and only reset once we've
      // reached the end. This helps avoid starving higher-ordered requests.
      auto iter = m_entries.upper_bound(m_lastKey);
      iter = iter == m_entries.end() ? m_entries.begin() : iter;

      if (iter == m_entries.end())
        break;

      if (totalSize && totalSize + iter->first.size > size)
        break;

      // Remove resource look-up entry
      m_resources.erase(iter->second.resource);

      // Reduce number of resource evictions performed per request by
      // overestimating the amount of memory moved. May reduce stutter
      // in high-ish frame rate scenarios.
      totalSize += iter->second.mode.test(DxvkAllocationMode::NoDeviceMemory)
        ? iter->first.size * 16u
        : iter->first.size;

      result.push_back(std::move(iter->second));
      m_lastKey = iter->first;

      iter = m_entries.erase(iter);
    }

    return result;
  }


  bool DxvkRelocationList::addResource(
          Rc<DxvkPagedResource>&&     resource,
    const DxvkResourceAllocation*     allocation,
          DxvkAllocationModes         mode,
          bool                        changesResidency) {
    DxvkResourceMemoryInfo key = { };
    key.offset = resource->cookie();

    if (allocation)
      key = allocation->getMemoryInfo();

    std::lock_guard lock(m_mutex);

    // Check if we already have an entry for the given resource, and
    // decide which one to honor based on the allocation mode. We must
    // avoid processing the same resource twice, both because relocation
    // doesn't synchronize and because it would waste memory.
    auto resourceEntry = m_resources.emplace(resource, key);

    if (!resourceEntry.second) {
      auto oldEntry = m_entries.find(resourceEntry.first->second);

      if (oldEntry != m_entries.end()) {
        // Prioritize eviction or residency over plain defragmentation
        // to ensure that defragmentation doesn't cause starvation.
        // Otherwise, prioritize the more recent request.
        if (oldEntry->second.mode != mode && oldEntry->second.changesResidency && !changesResidency)
          return false;

        m_entries.erase(oldEntry);
      }

      resourceEntry.first->second = key;
    }

    m_entries.emplace(std::piecewise_construct,
      std::forward_as_tuple(key),
      std::forward_as_tuple(std::move(resource), mode, changesResidency));

    return true;
  }


  void DxvkRelocationList::clear() {
    std::lock_guard lock(m_mutex);
    m_resources.clear();
    m_entries.clear();
  }




  DxvkMemoryAllocator::DxvkMemoryAllocator(DxvkDevice* device)
  : m_device(device), m_sharingModeInfo(m_device->getSharingMode()) {
    VkPhysicalDeviceMemoryProperties memInfo = m_device->adapter()->memoryProperties();

    m_memTypeCount = memInfo.memoryTypeCount;
    m_memHeapCount = memInfo.memoryHeapCount;

    for (uint32_t i = 0; i < m_memHeapCount; i++) {
      auto& heap = m_memHeaps[i];

      heap.index = i;
      heap.memoryBudget = memInfo.memoryHeaps[i].size;
      heap.properties = memInfo.memoryHeaps[i];
      heap.enforceBudget = !m_device->isUnifiedMemoryArchitecture()
        && m_device->properties().core.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    }

    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      auto& type = m_memTypes[i];

      type.index = i;
      type.properties = memInfo.memoryTypes[i];
      type.heap = &m_memHeaps[type.properties.heapIndex];
      type.heap->memoryTypes |= 1u << i;

      type.devicePool.maxChunkSize = determineMaxChunkSize(type, false);
      type.mappedPool.maxChunkSize = determineMaxChunkSize(type, true);

      // Uncached system memory is going to be used for large temporary allocations
      // during resource creation. Account for that by always using full-sized chunks.
      if ((type.properties.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
       && !(type.properties.propertyFlags & (VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)))
        type.mappedPool.nextChunkSize = type.mappedPool.maxChunkSize;
    }

    determineMemoryTypesWithPropertyFlags();

    if (device->features().core.features.sparseBinding)
      m_sparseMemoryTypes = determineSparseMemoryTypes(device);

    determineBufferUsageFlagsPerMemoryType();

    updateMemoryHeapBudgets();
  }
  
  
  DxvkMemoryAllocator::~DxvkMemoryAllocator() {
    auto vk = m_device->vkd();

    // Free all resources that are still queued up for relocation
    // before destroying any allocator structures
    m_relocations.clear();

    // Destroy shared caches so that any allocations
    // that are still alive get returned to the device
    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      if (m_memTypes[i].sharedCache)
        delete m_memTypes[i].sharedCache;
    }

    // Now that no allocations are alive, we can free chunks
    for (uint32_t i = 0; i < m_memHeapCount; i++)
      freeEmptyChunksInHeap(m_memHeaps[i], VkDeviceSize(-1), high_resolution_clock::time_point());

    // Ensure adapter allocation statistics are consistent
    // when the deivce is being destroyed
    for (uint32_t i = 0; i < m_memHeapCount; i++) {
      m_device->notifyMemoryStats(i,
        -m_adapterHeapStats[i].memoryAllocated,
        -m_adapterHeapStats[i].memoryUsed);
    }
  }
  
  
  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::allocateMemory(
    const VkMemoryRequirements&             requirements,
    const DxvkAllocationInfo&               allocationInfo) {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    Rc<DxvkResourceAllocation> allocation;
    bool isFallback = false;

    // If we're allocating device-local memory, only consider memory types from
    // the first reported heap. This way, we avoid falling back to HVV on systems
    // without resizeable BAR by accident.
    uint32_t memoryTypeMask = requirements.memoryTypeBits & getMemoryTypeMask(allocationInfo.properties);

    if (memoryTypeMask && (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
      memoryTypeMask &= m_memTypes[bit::tzcnt(memoryTypeMask)].heap->memoryTypes;

    // Ensure the allocation size is also aligned
    VkDeviceSize size = align(requirements.size, requirements.alignment);

    for (auto typeIndex : bit::BitMask(memoryTypeMask)) {
      auto& type = m_memTypes[typeIndex];

      // Use correct memory pool depending on property flags. This way we avoid
      // wasting address space on fallback allocations, or on UMA devices that
      // only expose one memory type.
      auto& selectedPool = (allocationInfo.properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
        ? type.mappedPool
        : type.devicePool;

      // Always try to suballocate first, even if the allocation is
      // very large. We will decide what to do if this fails.
      int64_t address = selectedPool.alloc(size, requirements.alignment);

      if (likely(address >= 0)) {
        allocation = createAllocation(type, selectedPool, address, size, allocationInfo);
        break;
      }

      // If we're not allowed to allocate additional device memory, move on.
      // Also do not try to revive any chunks marked for defragmentation since
      // that would defeat the purpose.
      if (allocationInfo.mode.test(DxvkAllocationMode::NoAllocation))
        continue;

      // Otherwise, if there are any chunks marked for defragmentation, stop
      // that process and use any available memory for new allocations.
      if (selectedPool.pageAllocator.reviveChunks()) {
        address = selectedPool.alloc(size, requirements.alignment);

        if (address >= 0) {
          allocation = createAllocation(type, selectedPool, address, size, allocationInfo);
          break;
        }
      }

      // If the allocation is very large, use a dedicated allocation instead
      // of creating a new chunk. This way we avoid excessive fragmentation,
      // especially when a multiple such resources are created at once.
      VkDeviceSize maxChunkSize = selectedPool.maxChunkSize;
      uint32_t minResourcesPerChunk = 4u;

      if (allocationInfo.properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
        if (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
          // For HVV allocations, it may be beneficial to ignore the chunk size
          // limit if the resource is large. HVV is usually slow to allocate
          // from and may be very limited in size, so we should avoid dedicated
          // allocations as well as fragmentation as much as possible.
          maxChunkSize = DxvkPageAllocator::MaxChunkSize / (env::is32BitHostPlatform() ? 4u : 1u);
          maxChunkSize = std::min(maxChunkSize, type.heap->properties.size / MinAllocationsPerHeap);
          maxChunkSize = std::max(maxChunkSize, selectedPool.maxChunkSize);

          // Unlike on system memory heaps, we want to try and fit in multiple
          // allocations into one chunk because these tend to get discarded often.
          minResourcesPerChunk = std::clamp(uint32_t(maxChunkSize / size), 1u, 3u);
        } else {
          // System memory allocations tend to be more volatile, just be lenient
          // here and allow a single resource to fill an entire chunk. We will
          // generally keep multiple chunks of these types around anyway.
          minResourcesPerChunk = 1u;
        }
      }

      if (size * minResourcesPerChunk > maxChunkSize) {
        DxvkDeviceMemory memory = allocateDeviceMemory(type, requirements.size, nullptr);

        if (memory.memory) {
          mapDeviceMemory(memory, allocationInfo.properties);
          allocation = createAllocation(type, memory, allocationInfo);
          break;
        }
      } else {
        // Try to allocate a new chunk that is large enough to hold
        // multiple resources of the type we're tying to allocate.
        VkDeviceSize desiredSize = selectedPool.nextChunkSize;

        while (desiredSize < size * minResourcesPerChunk)
          desiredSize *= 2u;

        if (allocateChunkInPool(type, selectedPool, allocationInfo.properties, size, desiredSize)) {
          address = selectedPool.alloc(size, requirements.alignment);
          allocation = createAllocation(type, selectedPool, address, size, allocationInfo);
          break;
        }
      }

      /* Only probe another memory type as a fallback. This is e.g. relevant
       * on Intel where we have two deice-local memory types for different
       * kinds of resources and one is compressed. */
      if (allocationInfo.mode.test(DxvkAllocationMode::NoFallback))
        break;

      isFallback = true;
    }

    if (allocation && isFallback)
      allocation->m_flags.set(DxvkAllocationFlag::Fallback);

    return allocation;
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::allocateDedicatedMemory(
    const VkMemoryRequirements&             requirements,
    const DxvkAllocationInfo&               allocationInfo,
    const void*                             next) {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    Rc<DxvkResourceAllocation> allocation;
    bool isFallback = false;

    for (auto typeIndex : bit::BitMask(requirements.memoryTypeBits & getMemoryTypeMask(allocationInfo.properties))) {
      auto& type = m_memTypes[typeIndex];
      DxvkDeviceMemory memory = allocateDeviceMemory(type, requirements.size, next);

      if (likely(memory.memory != VK_NULL_HANDLE)) {
        mapDeviceMemory(memory, allocationInfo.properties);
        allocation = createAllocation(type, memory, allocationInfo);
        break;
      }

      if (allocationInfo.mode.test(DxvkAllocationMode::NoFallback))
        break;

      isFallback = true;
    }

    if (allocation && isFallback)
      allocation->m_flags.set(DxvkAllocationFlag::Fallback);

    return allocation;
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::createBufferResource(
    const VkBufferCreateInfo&         createInfo,
    const DxvkAllocationInfo&         allocationInfo,
          DxvkLocalAllocationCache*   allocationCache) {
    Rc<DxvkResourceAllocation> allocation;

    if (likely(!createInfo.flags)) {
      VkMemoryRequirements memoryRequirements = { };
      memoryRequirements.size = createInfo.size;
      memoryRequirements.alignment = GlobalBufferAlignment;
      memoryRequirements.memoryTypeBits = m_globalBufferMemoryTypes;

      if (unlikely(createInfo.usage & ~m_globalBufferUsageFlags))
        memoryRequirements.memoryTypeBits = findGlobalBufferMemoryTypeMask(createInfo.usage);

      if (unlikely(allocationInfo.mode.test(DxvkAllocationMode::NoDeviceMemory)))
        memoryRequirements.memoryTypeBits &= ~getMemoryTypeMask(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

      if (likely(memoryRequirements.memoryTypeBits)) {
        bool allowSuballocation = true;

        // If the given allocation cache supports the memory types and usage
        // flags that we need, try to use it to service this allocation.
        // Only use the allocation cache for mappable allocations since those
        // are expected to happen frequently.
        if (allocationCache && createInfo.size <= DxvkLocalAllocationCache::MaxSize
         && allocationCache->m_memoryTypes && !(allocationCache->m_memoryTypes & ~memoryRequirements.memoryTypeBits)
         && (allocationInfo.properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) {
          allocation = allocationCache->allocateFromCache(createInfo.size);

          if (likely(allocation))
            return allocation;

          // If the cache is currently empty for the required allocation size,
          // make sure it's not. This will also initialize the shared caches
          // for any relevant memory pools as necessary.
          if (refillAllocationCache(allocationCache, memoryRequirements, allocationInfo.properties))
            return allocationCache->allocateFromCache(createInfo.size);
        }

        // If there is at least one memory type that supports the required
        // buffer usage flags and requested memory properties, suballocate
        // from a global buffer.
        if (likely(allowSuballocation)) {
          allocation = allocateMemory(memoryRequirements, allocationInfo);

          if (likely(allocation && allocation->m_buffer))
            return allocation;

          if (!allocation && (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
           && !allocationInfo.mode.test(DxvkAllocationMode::NoFallback)) {
            DxvkAllocationInfo fallbackInfo = allocationInfo;
            fallbackInfo.properties &= ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

            allocation = allocateMemory(memoryRequirements, fallbackInfo);

            if (likely(allocation && allocation->m_buffer)) {
              allocation->m_flags.set(DxvkAllocationFlag::Fallback);
              return allocation;
            }
          }

          // If we can't get an allocation for a global buffer, there's no
          // real point in retrying with a dedicated buffer since the result
          // will most likely be the same.
          if (!allocation) {
            if (allocationInfo.mode.isClear()) {
              logMemoryError(memoryRequirements);
              logResourceInfo(createInfo);
              logMemoryStats();
            }

            return nullptr;
          }

          // If we end up here with an allocation but no buffer, something
          // is weird, but we can keep the allocation around for now.
          if (!allocation->m_buffer) {
            Logger::err(str::format("Got allocation from memory type ",
              allocation->m_type->index, " without global buffer"));
          }
        }
      }
    }

    // If we can't suballocate from an existing global buffer
    // for any reason, create a dedicated buffer resource.
    auto vk = m_device->vkd();

    VkBuffer buffer = VK_NULL_HANDLE;
    VkResult vr = vk->vkCreateBuffer(vk->device(),
      &createInfo, nullptr, &buffer);

    if (vr != VK_SUCCESS) {
      throw DxvkError(str::format("Failed to create buffer: ", vr,
        "\n  size:    ", createInfo.size,
        "\n  usage:   ", std::hex, createInfo.usage,
        "\n  flags:   ", createInfo.flags));
    }

    if (!(createInfo.flags & VK_BUFFER_CREATE_SPARSE_BINDING_BIT)) {
      VkBufferMemoryRequirementsInfo2 requirementInfo = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2 };
      requirementInfo.buffer = buffer;

      VkMemoryRequirements2 requirements = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
      vk->vkGetBufferMemoryRequirements2(vk->device(), &requirementInfo, &requirements);

      if (unlikely(allocationInfo.mode.test(DxvkAllocationMode::NoDeviceMemory)))
        requirements.memoryRequirements.memoryTypeBits &= ~getMemoryTypeMask(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

      // When allocating memory for a descriptor heap, use a dedicated allocation. We
      // can expect these to be long-lived and mapped, and potentially use a dedicated
      // memory type that may have unexpected size restrictions. Also make sure not
      // to ever relocate these buffers since they require a stable GPU address.
      if (createInfo.usage & (DescriptorBufferUsage | DescriptorHeapUsage)) {
        VkMemoryDedicatedAllocateInfo dedicatedInfo = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO };
        dedicatedInfo.buffer = buffer;

        if ((allocation = allocateDedicatedMemory(requirements.memoryRequirements, allocationInfo, &dedicatedInfo)))
          allocation->m_flags.clr(DxvkAllocationFlag::CanMove);
      }

      // If we have an existing global allocation from earlier, make sure it is suitable
      if (!allocation || !(requirements.memoryRequirements.memoryTypeBits & (1u << allocation->m_type->index))
       || (allocation->m_size < requirements.memoryRequirements.size)
       || (allocation->m_address & requirements.memoryRequirements.alignment))
        allocation = allocateMemory(requirements.memoryRequirements, allocationInfo);

      if (!allocation && (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
       && !allocationInfo.mode.test(DxvkAllocationMode::NoFallback)) {
        DxvkAllocationInfo fallbackInfo = allocationInfo;
        fallbackInfo.properties &= ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

        allocation = allocateMemory(requirements.memoryRequirements, fallbackInfo);
        allocation->m_flags.set(DxvkAllocationFlag::Fallback);
      }

      if (!allocation && allocationInfo.mode.isClear()) {
        logMemoryError(requirements.memoryRequirements);
        logResourceInfo(createInfo);
        logMemoryStats();
      }
    } else {
      auto pageTable = new DxvkSparsePageTable(m_device, createInfo, buffer);
      allocation = allocateSparsePageTable(pageTable, allocationInfo);
    }

    if (!allocation) {
      vk->vkDestroyBuffer(vk->device(), buffer, nullptr);
      return nullptr;
    }

    // Transfer ownership of te Vulkan buffer to the allocation
    // and set up all remaining properties.
    allocation->m_flags.set(DxvkAllocationFlag::OwnsBuffer);
    allocation->m_buffer = buffer;
    allocation->m_bufferOffset = 0u;
    allocation->m_bufferAddress = 0u;

    // Bind memory if the buffer is not sparse
    if (allocation->m_memory) {
      vr = vk->vkBindBufferMemory(vk->device(), allocation->m_buffer,
        allocation->m_memory, allocation->m_address & DxvkPageAllocator::ChunkAddressMask);

      if (vr != VK_SUCCESS) {
        throw DxvkError(str::format("Failed to bind buffer memory: ", vr,
          "\n  size:    ", createInfo.size,
          "\n  usage:   ", std::hex, createInfo.usage,
          "\n  flags:   ", createInfo.flags));
      }
    }

    // Query device address after binding memory, or the address would be invalid
    if (createInfo.usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
      allocation->m_bufferAddress = getBufferDeviceAddress(buffer);

    return allocation;
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::createImageResource(
    const VkImageCreateInfo&          createInfo,
    const DxvkAllocationInfo&         allocationInfo,
    const void*                       next) {
    auto vk = m_device->vkd();

    VkImage image = VK_NULL_HANDLE;
    VkResult vr = vk->vkCreateImage(vk->device(), &createInfo, nullptr, &image);

    if (vr != VK_SUCCESS) {
      throw DxvkError(str::format("Failed to create image: ", vr,
        "\n  type:    ", createInfo.imageType,
        "\n  format:  ", createInfo.format,
        "\n  extent:  ", createInfo.extent.width, "x", createInfo.extent.height, "x", createInfo.extent.depth,
        "\n  layers:  ", createInfo.arrayLayers,
        "\n  mips:    ", createInfo.mipLevels,
        "\n  samples: ", createInfo.samples));
    }

    bool isFallback = false;

    // Check memory requirements, including whether or not we need a dedicated allocation
    VkMemoryDedicatedRequirements dedicatedRequirements = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };

    VkImageMemoryRequirementsInfo2 requirementInfo = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2 };
    requirementInfo.image = image;

    VkMemoryRequirements2 requirements = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &dedicatedRequirements };
    vk->vkGetImageMemoryRequirements2(vk->device(), &requirementInfo, &requirements);

    // For shared resources, we always require a dedicated allocation
    if (nextChainIsSharedResource(next)) {
      dedicatedRequirements.requiresDedicatedAllocation = VK_TRUE;
      dedicatedRequirements.prefersDedicatedAllocation = VK_TRUE;
    }

    if (!dedicatedRequirements.requiresDedicatedAllocation && allocationInfo.mode.test(DxvkAllocationMode::NoDedicated))
      dedicatedRequirements.prefersDedicatedAllocation = VK_FALSE;

    Rc<DxvkResourceAllocation> allocation;

    if (!(createInfo.flags & VK_IMAGE_CREATE_SPARSE_BINDING_BIT)) {
      // Force the resource to go into a system memory type if requested
      if (unlikely(allocationInfo.mode.test(DxvkAllocationMode::NoDeviceMemory)))
        requirements.memoryRequirements.memoryTypeBits &= ~getMemoryTypeMask(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

      // If a dedicated allocation is at least preferred for this resource, try this first
      if (!allocation && dedicatedRequirements.prefersDedicatedAllocation
       && !allocationInfo.mode.test(DxvkAllocationMode::NoAllocation)) {
        VkMemoryDedicatedAllocateInfo dedicatedInfo = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, next };
        dedicatedInfo.image = image;

        allocation = allocateDedicatedMemory(requirements.memoryRequirements,
          allocationInfo, &dedicatedInfo);

        // Only retry with a dedicated sysmem allocation if a dedicated allocation
        // is required. Otherwise, we should try to suballocate in device memory.
        if (!allocation && dedicatedRequirements.requiresDedicatedAllocation
         && !allocationInfo.mode.test(DxvkAllocationMode::NoFallback)
         && (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
          DxvkAllocationInfo fallbackInfo = allocationInfo;
          fallbackInfo.properties &= ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

          allocation = allocateDedicatedMemory(requirements.memoryRequirements,
            fallbackInfo, &dedicatedInfo);
        }

        if (!allocation)
          isFallback = true;
      }

      if (!allocation && !dedicatedRequirements.requiresDedicatedAllocation
       && (!allocationInfo.mode.test(DxvkAllocationMode::NoSuballocation) || !isFallback)) {
        // Pad alignment as necessary to not overlap tiled and linear memory.
        if (createInfo.tiling == VK_IMAGE_TILING_OPTIMAL) {
          requirements.memoryRequirements.alignment = std::max(
            requirements.memoryRequirements.alignment,
            m_device->properties().core.properties.limits.bufferImageGranularity);
        }

        // Try to suballocate memory and fall back to system memory on error.
        allocation = allocateMemory(requirements.memoryRequirements, allocationInfo);

        if (!allocation && (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
         && !allocationInfo.mode.test(DxvkAllocationMode::NoFallback)) {
          DxvkAllocationInfo fallbackInfo = allocationInfo;
          fallbackInfo.properties &= ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

          allocation = allocateMemory(requirements.memoryRequirements, fallbackInfo);
          isFallback = true;
        }
      }
    } else {
      // Create a sparse page table and determine whether we need to allocate
      // actual memory for the metadata aspect of the image or not.
      auto pageTable = std::make_unique<DxvkSparsePageTable>(m_device, createInfo, image);
      auto pageProperties = pageTable->getProperties();

      if (pageProperties.metadataPageCount) {
        VkMemoryRequirements metadataRequirements = { };
        metadataRequirements.size = SparseMemoryPageSize * pageProperties.metadataPageCount;
        metadataRequirements.alignment = SparseMemoryPageSize;
        metadataRequirements.memoryTypeBits = requirements.memoryRequirements.memoryTypeBits;

        DxvkAllocationInfo metadataInfo = { };
        metadataInfo.properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

        allocation = allocateMemory(metadataRequirements, metadataInfo);

        if (!allocation) {
          metadataInfo.properties = 0u;
          allocation = allocateMemory(metadataRequirements, metadataInfo);
        }

        if (allocation)
          allocation->m_sparsePageTable = pageTable.release();
      } else {
        // Just need a page table, but no memory
        allocation = allocateSparsePageTable(pageTable.release(), allocationInfo);
      }
    }

    if (!allocation) {
      vk->vkDestroyImage(vk->device(), image, nullptr);

      if (allocationInfo.mode.isClear()) {
        logMemoryError(requirements.memoryRequirements);
        logResourceInfo(createInfo);
        logMemoryStats();
      }

      return nullptr;
    }

    // Set up allocation object and bind memory
    allocation->m_flags.set(DxvkAllocationFlag::OwnsImage);
    allocation->m_image = image;

    if (isFallback)
      allocation->m_flags.set(DxvkAllocationFlag::Fallback);

    if (allocation->m_memory) {
      vr = vk->vkBindImageMemory(vk->device(), image, allocation->m_memory,
        allocation->m_address & DxvkPageAllocator::ChunkAddressMask);

      if (vr != VK_SUCCESS) {
        throw DxvkError(str::format("Failed to bind image memory: ", vr,
          "\n  type:    ", createInfo.imageType,
          "\n  format:  ", createInfo.format,
          "\n  extent:  ", createInfo.extent.width, "x", createInfo.extent.height, "x", createInfo.extent.depth,
          "\n  layers:  ", createInfo.arrayLayers,
          "\n  mips:    ", createInfo.mipLevels,
          "\n  samples: ", createInfo.samples));
      }
    }

    if (allocationInfo.handleType != VK_EXTERNAL_MEMORY_HANDLE_TYPE_FLAG_BITS_MAX_ENUM) {
      HANDLE importHandle = nullptr;

      for (auto s = reinterpret_cast<const VkBaseInStructure*>(next); s; s = s->pNext) {
        if (s->sType == VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR)
          importHandle = reinterpret_cast<const VkImportMemoryWin32HandleInfoKHR*>(s)->handle;
      }

      allocation->initKmtHandles(allocationInfo.handleType, importHandle);
    }

    return allocation;
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::createSparsePage() {
    VkMemoryRequirements requirements = { };
    requirements.size = SparseMemoryPageSize;
    requirements.alignment = SparseMemoryPageSize;
    requirements.memoryTypeBits = m_sparseMemoryTypes;

    // Try device memory first, fall back to system memory if that fails.
    // We might get an allocation with a global buffer, just ignore that.
    DxvkAllocationInfo allocationInfo = { };
    allocationInfo.properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

    auto allocation = allocateMemory(requirements, allocationInfo);

    if (!allocation) {
      allocationInfo.properties = 0u;
      allocation = allocateMemory(requirements, allocationInfo);
    }

    if (!allocation)
      return nullptr;

    return allocation;
  }


  DxvkLocalAllocationCache DxvkMemoryAllocator::createAllocationCache(
          VkBufferUsageFlags          bufferUsage,
          VkMemoryPropertyFlags       properties) {
    uint32_t memoryTypeMask = m_globalBufferMemoryTypes;

    if (bufferUsage & ~m_globalBufferUsageFlags)
      memoryTypeMask = findGlobalBufferMemoryTypeMask(bufferUsage);

    memoryTypeMask &= getMemoryTypeMask(properties);
    return DxvkLocalAllocationCache(this, memoryTypeMask);
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::importBufferResource(
    const VkBufferCreateInfo&         createInfo,
    const DxvkAllocationInfo&         allocationInfo,
    const DxvkBufferImportInfo&       importInfo) {
    std::lock_guard lock(m_mutex);

    Rc<DxvkResourceAllocation> allocation = m_allocationPool.create(this, nullptr);
    allocation->m_flags.set(DxvkAllocationFlag::Imported);
    allocation->m_resourceCookie = allocationInfo.resourceCookie;
    allocation->m_size = createInfo.size;
    allocation->m_mapPtr = importInfo.mapPtr;
    allocation->m_buffer = importInfo.buffer;
    allocation->m_bufferOffset = importInfo.offset;

    if (createInfo.usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
      allocation->m_bufferAddress = getBufferDeviceAddress(importInfo.buffer) + importInfo.offset;

    return allocation;
  }


  Rc<DxvkResourceAllocation> DxvkMemoryAllocator::importImageResource(
    const VkImageCreateInfo&          createInfo,
    const DxvkAllocationInfo&         allocationInfo,
          VkImage                     imageHandle) {
    std::lock_guard lock(m_mutex);

    Rc<DxvkResourceAllocation> allocation = m_allocationPool.create(this, nullptr);
    allocation->m_flags.set(DxvkAllocationFlag::Imported);
    allocation->m_resourceCookie = allocationInfo.resourceCookie;
    allocation->m_image = imageHandle;

    return allocation;
  }


  DxvkDeviceMemory DxvkMemoryAllocator::allocateDeviceMemory(
          DxvkMemoryType&       type,
          VkDeviceSize          size,
    const void*                 next) {
    auto vk = m_device->vkd();

    // If global buffers are enabled for this allocation, pad the allocation size
    // to a multiple of the global buffer alignment. This can happen when we create
    // a dedicated allocation for a large resource.
    if (type.bufferUsage && !next)
      size = align(size, GlobalBufferAlignment);

    // Preemptively free some unused allocations to reduce memory waste.
    freeEmptyChunksForType(type, size, high_resolution_clock::now());

    // If we're exceeding vram budget on a dedicated GPU, fall back to system memory.
    bool resourceIsShared = nextChainIsSharedResource(next);

    if (!resourceIsShared && type.heap->enforceBudget && (getMemoryStats(type.heap->index).memoryAllocated + size > type.heap->memoryBudget))
      return DxvkDeviceMemory();

    VkMemoryAllocateInfo memoryInfo = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, next };
    memoryInfo.allocationSize = size;
    memoryInfo.memoryTypeIndex = type.index;

    // Decide on a memory priority based on the memory type and allocation properties
    VkMemoryPriorityAllocateInfoEXT priorityInfo = { VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT };

    if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
      if (next) {
        // Dedicated allocation, may or may not be a shared resource. Assign this the
        // highest priority since this is expected to be a high-bandwidth resource,
        // such as a render target or a descriptor heap. The latter may be host-visible.
        priorityInfo.priority = 1.0f;
      } else if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
        // Regular HVV allocation. Give this a low priority since these are typically
        // useful when when placed in system memory.
        priorityInfo.priority = 0.1f;
      } else {
        // Standard priority for resource allocations
        priorityInfo.priority = 0.5f;
      }

      if (m_device->features().extMemoryPriority.memoryPriority)
        priorityInfo.pNext = std::exchange(memoryInfo.pNext, &priorityInfo);
    }

    // If buffers can be created on this memory type, also enable the device address bit
    VkMemoryAllocateFlagsInfo memoryFlags = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO };

    if (type.bufferUsage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
      memoryFlags.pNext = std::exchange(memoryInfo.pNext, &memoryFlags);
      memoryFlags.flags |= VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    }

    // Try to allocate memory. If this fails, free any remaining
    // unused memory from the heap and try again.
    DxvkDeviceMemory result = { };
    result.size = size;

    if (vk->vkAllocateMemory(vk->device(), &memoryInfo, nullptr, &result.memory)) {
      freeEmptyChunksInHeap(*type.heap, VkDeviceSize(-1), high_resolution_clock::time_point());

      if (vk->vkAllocateMemory(vk->device(), &memoryInfo, nullptr, &result.memory))
        return DxvkDeviceMemory();
    }

    // Technically redundant if EXT_memory_priority is also supported, but this shouldn't hurt
    if (m_device->features().extPageableDeviceLocalMemory.pageableDeviceLocalMemory)
      vk->vkSetDeviceMemoryPriorityEXT(vk->device(), result.memory, priorityInfo.priority);

    // Create global buffer if the allocation supports it
    if (type.bufferUsage && !next) {
      VkBuffer buffer = VK_NULL_HANDLE;

      VkBufferCreateInfo bufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
      bufferInfo.size = size;
      bufferInfo.usage = type.bufferUsage;
      m_sharingModeInfo.fill(bufferInfo);

      VkResult status = vk->vkCreateBuffer(vk->device(), &bufferInfo, nullptr, &buffer);

      if (status == VK_SUCCESS) {
        VkBufferMemoryRequirementsInfo2 memInfo = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2 };
        memInfo.buffer = buffer;

        VkMemoryRequirements2 requirements = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
        vk->vkGetBufferMemoryRequirements2(vk->device(), &memInfo, &requirements);

        if ((requirements.memoryRequirements.size == size)
         && (requirements.memoryRequirements.memoryTypeBits & (1u << type.index))) {
          status = vk->vkBindBufferMemory(vk->device(), buffer, result.memory, 0);

          if (status == VK_SUCCESS) {
            result.buffer = buffer;

            if (type.bufferUsage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
              result.gpuVa = getBufferDeviceAddress(buffer);
          }
        }

        if (!result.buffer)
          vk->vkDestroyBuffer(vk->device(), buffer, nullptr);
      }

      if (!result.buffer) {
        Logger::warn(str::format("Failed to create global buffer:",
          "\n  size:  ", std::dec, size,
          "\n  usage: ", std::hex, type.bufferUsage,
          "\n  type:  ", std::dec, type.index));
      }
    }

    result.cookie = ++m_nextCookie;

    if (unlikely(m_device->debugFlags().test(DxvkDebugFlag::Capture)))
      assignMemoryDebugName(result, type);

    type.stats.memoryAllocated += size;
    return result;
  }


  void DxvkMemoryAllocator::assignMemoryDebugName(
    const DxvkDeviceMemory&     memory,
    const DxvkMemoryType&       type) {
    auto vk = m_device->vkd();

    const char* memoryType = "Unspecified memory";

    if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
      if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
        memoryType = "Cached system memory";
      else if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
        memoryType = "Mapped video memory";
      else
        memoryType = "Write-combined system memory";
    } else if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
      memoryType = "Video memory";
    }

    std::string memoryName = str::format(memoryType, " (", memory.cookie, ")");

    VkDebugUtilsObjectNameInfoEXT nameInfo = { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    nameInfo.objectType = VK_OBJECT_TYPE_DEVICE_MEMORY;
    nameInfo.objectHandle = vk::getObjectHandle(memory.memory);
    nameInfo.pObjectName = memoryName.c_str();

    vk->vkSetDebugUtilsObjectNameEXT(vk->device(), &nameInfo);

    if (memory.buffer) {
      std::string bufferName = str::format("Global buffer (", memory.cookie, ")");

      nameInfo.objectType = VK_OBJECT_TYPE_BUFFER;
      nameInfo.objectHandle = vk::getObjectHandle(memory.buffer);
      nameInfo.pObjectName = bufferName.c_str();

      vk->vkSetDebugUtilsObjectNameEXT(vk->device(), &nameInfo);
    }
  }


  bool DxvkMemoryAllocator::allocateChunkInPool(
          DxvkMemoryType&       type,
          DxvkMemoryPool&       pool,
          VkMemoryPropertyFlags properties,
          VkDeviceSize          requiredSize,
          VkDeviceSize          desiredSize) {
    // Try to allocate device memory. If the allocation fails, retry with
    // a smaller size until we reach a point where we cannot service the
    // allocation.
    DxvkDeviceMemory chunk = { };

    while (!chunk.memory && desiredSize >= std::max(requiredSize, DxvkMemoryPool::MinChunkSize)) {
      chunk = allocateDeviceMemory(type, desiredSize, nullptr);
      desiredSize /= 2u;
    }

    if (!chunk.memory)
      return false;

    mapDeviceMemory(chunk, properties);

    // If we expect the application to require more memory in the
    // future, increase the chunk size for subsequent allocations.
    if (pool.nextChunkSize < pool.maxChunkSize
     && pool.nextChunkSize <= type.stats.memoryAllocated / 2u)
      pool.nextChunkSize *= 2u;

    // Add the newly created chunk to the pool
    uint32_t chunkIndex = pool.pageAllocator.addChunk(chunk.size);

    pool.chunks.resize(std::max<size_t>(pool.chunks.size(), chunkIndex + 1u));
    pool.chunks[chunkIndex].memory = chunk;
    pool.chunks[chunkIndex].unusedTime = high_resolution_clock::time_point();
    pool.chunks[chunkIndex].canMove = true;
    return true;
  }


  DxvkResourceAllocation* DxvkMemoryAllocator::createAllocation(
          DxvkMemoryType&       type,
          DxvkMemoryPool&       pool,
          VkDeviceSize          address,
          VkDeviceSize          size,
    const DxvkAllocationInfo&   allocationInfo) {
    type.stats.memoryUsed += size;

    uint32_t chunkIndex = address >> DxvkPageAllocator::ChunkAddressBits;
    VkDeviceSize offset = address & DxvkPageAllocator::ChunkAddressMask;

    auto& chunk = pool.chunks[chunkIndex];
    chunk.unusedTime = high_resolution_clock::time_point();

    auto allocation = m_allocationPool.create(this, &type);

    if (!(allocationInfo.properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && allocationInfo.resourceCookie)
      allocation->m_flags.set(DxvkAllocationFlag::CanMove);

    allocation->m_resourceCookie = allocationInfo.resourceCookie;
    allocation->m_memory = chunk.memory.memory;
    allocation->m_address = address;
    allocation->m_size = size;

    if (chunk.memory.mapPtr) {
      allocation->m_mapPtr = reinterpret_cast<char*>(chunk.memory.mapPtr) + offset;

      if (unlikely(m_device->config().zeroMappedMemory)) {
        // Some games will not write mapped buffers and will break if
        // there is any stale data stored within. Clear when the allocation is
        // freed, so that subsequent allocations will receive cleared buffers.
        allocation->m_flags.set(DxvkAllocationFlag::ClearOnFree);
      }
    }

    if (chunk.memory.buffer) {
      allocation->m_buffer = chunk.memory.buffer;
      allocation->m_bufferOffset = offset;
      allocation->m_bufferAddress = chunk.memory.gpuVa
        ? chunk.memory.gpuVa + offset : 0u;
    }

    if (&pool == &type.devicePool)
      chunk.allocations.add(allocation);

    return allocation;
  }


  DxvkResourceAllocation* DxvkMemoryAllocator::allocateSparsePageTable(
          DxvkSparsePageTable*  sparsePageTable,
    const DxvkAllocationInfo&   allocationInfo) {
    std::lock_guard lock(m_mutex);

    auto allocation = m_allocationPool.create(this, nullptr);
    allocation->m_resourceCookie = allocationInfo.resourceCookie;
    allocation->m_sparsePageTable = sparsePageTable;

    return allocation;
  }


  DxvkResourceAllocation* DxvkMemoryAllocator::createAllocation(
          DxvkMemoryType&       type,
    const DxvkDeviceMemory&     memory,
    const DxvkAllocationInfo&   allocationInfo) {
    type.stats.memoryUsed += memory.size;

    auto allocation = m_allocationPool.create(this, &type);
    allocation->m_flags.set(DxvkAllocationFlag::OwnsMemory);

    if (memory.buffer)
      allocation->m_flags.set(DxvkAllocationFlag::OwnsBuffer);

    if (!(allocationInfo.properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && allocationInfo.resourceCookie) {
      allocation->m_flags.set(DxvkAllocationFlag::CanMove);

      if (allocationInfo.properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
        type.dedicatedAllocations.add(allocation);
    }

    allocation->m_resourceCookie = allocationInfo.resourceCookie;
    allocation->m_memory = memory.memory;
    allocation->m_address = DedicatedChunkAddress;
    allocation->m_size = memory.size;
    allocation->m_mapPtr = memory.mapPtr;

    allocation->m_buffer = memory.buffer;
    allocation->m_bufferAddress = memory.gpuVa;
    return allocation;
  }


  void DxvkMemoryAllocator::freeDeviceMemory(
          DxvkMemoryType&       type,
          DxvkDeviceMemory      memory) {
    auto vk = m_device->vkd();
    vk->vkDestroyBuffer(vk->device(), memory.buffer, nullptr);
    vk->vkFreeMemory(vk->device(), memory.memory, nullptr);

    type.stats.memoryAllocated -= memory.size;
  }


  void DxvkMemoryAllocator::freeAllocation(
          DxvkResourceAllocation* allocation) {
    if (allocation->m_flags.test(DxvkAllocationFlag::ClearOnFree)) {
      if (allocation->m_mapPtr)
        bit::bclear(allocation->m_mapPtr, allocation->m_size);
    }

    if (allocation->m_flags.test(DxvkAllocationFlag::CanCache)) {
      // Return cacheable allocations to the shared cache
      allocation->destroyBufferViews();

      if (allocation->m_type->sharedCache)
        allocation = allocation->m_type->sharedCache->freeAllocation(allocation);

      // If we get a list of allocations back from the
      // shared cache, free all of them in one go
      freeCachedAllocations(allocation);
    } else {
      std::unique_lock lock(m_mutex);

      if (likely(allocation->m_type)) {
        allocation->m_type->stats.memoryUsed -= allocation->m_size;

        if (unlikely(allocation->m_flags.test(DxvkAllocationFlag::OwnsMemory))) {
          // We free the actual allocation later, just update stats here.
          allocation->m_type->stats.memoryAllocated -= allocation->m_size;
          allocation->m_type->dedicatedAllocations.remove(allocation);
        } else {
          DxvkMemoryPool& pool = allocation->m_mapPtr
            ? allocation->m_type->mappedPool
            : allocation->m_type->devicePool;

          if (!allocation->m_mapPtr) {
            uint32_t chunkIndex = allocation->m_address >> DxvkPageAllocator::ChunkAddressBits;
            pool.chunks[chunkIndex].allocations.remove(allocation);
          }

          if (unlikely(pool.free(allocation->m_address, allocation->m_size))) {
            uint32_t chunkIndex = allocation->m_address >> DxvkPageAllocator::ChunkAddressBits;
            pool.chunks[chunkIndex].canMove = true;

            if (freeEmptyChunksInPool(*allocation->m_type, pool, 0, high_resolution_clock::now()))
              updateMemoryHeapStats(allocation->m_type->properties.heapIndex);
          }
        }
      }

      m_allocationPool.free(allocation);
    }
  }


  void DxvkMemoryAllocator::freeLocalCache(
          DxvkLocalAllocationCache* cache) {
    std::unique_lock lock(m_mutex);

    for (size_t i = 0; i < cache->m_pools.size(); i++)
      freeCachedAllocationsLocked(std::exchange(cache->m_pools[i], nullptr));
  }


  void DxvkMemoryAllocator::freeCachedAllocations(
          DxvkResourceAllocation* allocation) {
    if (allocation) {
      std::unique_lock lock(m_mutex);
      freeCachedAllocationsLocked(allocation);
    }
  }


  void DxvkMemoryAllocator::freeCachedAllocationsLocked(
          DxvkResourceAllocation* allocation) {
    while (allocation) {
      auto& pool = allocation->m_mapPtr
        ? allocation->m_type->mappedPool
        : allocation->m_type->devicePool;

      // Cached allocations may have a reference count of 0, but they
      // still own the memory, so make sure to release it here.
      allocation->m_type->stats.memoryUsed -= allocation->m_size;

      if (unlikely(pool.free(allocation->m_address, allocation->m_size))) {
        if (freeEmptyChunksInPool(*allocation->m_type, pool, 0, high_resolution_clock::now()))
          updateMemoryHeapStats(allocation->m_type->properties.heapIndex);
      }

      m_allocationPool.free(std::exchange(allocation, allocation->m_nextCached));
    }
  }


  void DxvkMemoryAllocator::freeEmptyChunksForType(
          DxvkMemoryType&       type,
          VkDeviceSize          allocationSize,
          high_resolution_clock::time_point time) {
    bool freed = false;

    // Always check the memory type that we actually want to allocate memory from first
    freed |= freeEmptyChunksInPool(type, type.devicePool, allocationSize, time);
    freed |= freeEmptyChunksInPool(type, type.mappedPool, allocationSize, time);

    // When allocating HVV, do not mess around with the main device-local memory type
    // since that is generally going to be far more important for performance. Instead,
    // simply fall back to system memory.
    VkMemoryPropertyFlags hvvFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    bool isHvv = (type.properties.propertyFlags & hvvFlags) == hvvFlags && type.heap->enforceBudget;

    if (!isHvv) {
      for (auto typeIndex : bit::BitMask(type.heap->memoryTypes & ~(1u << type.index))) {
        auto& type = m_memTypes[typeIndex];

        freed |= freeEmptyChunksInPool(type, type.devicePool, allocationSize, time);
        freed |= freeEmptyChunksInPool(type, type.mappedPool, allocationSize, time);
      }
    }

    if (freed)
      updateMemoryHeapStats(type.heap->index);
  }


  void DxvkMemoryAllocator::freeEmptyChunksInHeap(
    const DxvkMemoryHeap&       heap,
          VkDeviceSize          allocationSize,
          high_resolution_clock::time_point time) {
    bool freed = false;

    for (auto typeIndex : bit::BitMask(heap.memoryTypes)) {
      auto& type = m_memTypes[typeIndex];

      freed |= freeEmptyChunksInPool(type, type.devicePool, allocationSize, time);
      freed |= freeEmptyChunksInPool(type, type.mappedPool, allocationSize, time);
    }

    if (freed)
      updateMemoryHeapStats(heap.index);
  }


  bool DxvkMemoryAllocator::freeEmptyChunksInPool(
          DxvkMemoryType&       type,
          DxvkMemoryPool&       pool,
          VkDeviceSize          allocationSize,
          high_resolution_clock::time_point time) {
    // Allow for one unused max-size chunk on device-local memory types.
    // For mapped memory allocations, we need to be more lenient since
    // applications will frequently allocate staging buffers or dynamic
    // resources.
    VkDeviceSize maxUnusedMemory = pool.maxChunkSize;

    if (&pool == &type.mappedPool)
      maxUnusedMemory *= 4u;

    // Factor current memory allocation into the decision to free chunks
    VkDeviceSize heapBudget = type.heap->memoryBudget;
    VkDeviceSize heapAllocated = getMemoryStats(type.heap->index).memoryAllocated;

    VkDeviceSize unusedMemory = 0u;

    bool chunkFreed = false;

    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      DxvkMemoryChunk& chunk = pool.chunks[i];

      if (!chunk.memory.memory || pool.pageAllocator.pagesUsed(i))
        continue;

      // Free the chunk if it is smaller than the current chunk size of
      // the pool, since it is unlikely to be useful for future allocations.
      // Also free if the pending allocation would exceed the heap budget.
      bool shouldFree = (chunk.memory.size < pool.nextChunkSize && allocationSize)
        || allocationSize + heapAllocated > heapBudget
        || allocationSize > heapBudget;

      // If we still don't free the chunk under these conditions, count it
      // towards unused memory in the current memory pool. Once we exceed
      // the limit, free any empty chunk we encounter.
      if (!shouldFree) {
        unusedMemory += chunk.memory.size;
        shouldFree = unusedMemory > maxUnusedMemory;
      }

      // Free chunks that have not been used in some time, but only free
      // one chunk per iteration. Reset the timer if we already freed one.
      if (!shouldFree && time != high_resolution_clock::time_point()) {
        if (chunk.unusedTime == high_resolution_clock::time_point() || chunkFreed)
          chunk.unusedTime = time;
        else
          shouldFree = time - chunk.unusedTime >= std::chrono::seconds(20);
      }

      if (shouldFree) {
        freeDeviceMemory(type, chunk.memory);
        heapAllocated -= chunk.memory.size;

        chunk = DxvkMemoryChunk();
        pool.pageAllocator.removeChunk(i);

        chunkFreed = true;
      }
    }

    return chunkFreed;
  }


  int32_t DxvkMemoryAllocator::findEmptyChunkInPool(
    const DxvkMemoryPool&       pool,
          VkDeviceSize          minSize,
          VkDeviceSize          maxSize) const {
    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      const auto& chunk = pool.chunks[i].memory;

      if (chunk.memory && chunk.size >= minSize && chunk.size <= maxSize
       && !pool.pageAllocator.pagesUsed(i))
        return int32_t(i);
    }

    return -1;
  }


  void DxvkMemoryAllocator::mapDeviceMemory(
          DxvkDeviceMemory&     memory,
          VkMemoryPropertyFlags properties) {
    if (properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
      if (memory.mapPtr)
        return;

      auto vk = m_device->vkd();

      VkResult vr = vk->vkMapMemory(vk->device(),
        memory.memory, 0, memory.size, 0, &memory.mapPtr);

      if (vr != VK_SUCCESS) {
        throw DxvkError(str::format("Failed to map Vulkan memory: ", vr,
          "\n  size: ", memory.size, " bytes"));
      }

      if (m_device->config().zeroMappedMemory)
        bit::bclear(memory.mapPtr, memory.size);

      Logger::debug(str::format("Mapped memory region 0x", std::hex,
        reinterpret_cast<uintptr_t>(memory.mapPtr), " - 0x",
        reinterpret_cast<uintptr_t>(memory.mapPtr) + memory.size - 1u));
    } else {
      if (!memory.mapPtr)
        return;

      auto vk = m_device->vkd();
      vk->vkUnmapMemory(vk->device(), memory.memory);

      Logger::debug(str::format("Unmapped memory region 0x", std::hex,
        reinterpret_cast<uintptr_t>(memory.mapPtr), " - 0x",
        reinterpret_cast<uintptr_t>(memory.mapPtr) + memory.size - 1u));

      memory.mapPtr = nullptr;
    }
  }


  bool DxvkMemoryAllocator::refillAllocationCache(
          DxvkLocalAllocationCache*   cache,
    const VkMemoryRequirements&       requirements,
          VkMemoryPropertyFlags       properties) {
    // Ensure that all cached allocations report a power-of-two size.
    // The shared cache implementation currently relies on this.
    VkDeviceSize allocationSize = (VkDeviceSize(-1) >> bit::lzcnt(requirements.size - 1u)) + 1u;
    allocationSize = std::max(allocationSize, DxvkLocalAllocationCache::MinSize);

    // Maximum number of allocations when we miss in the shared cache
    uint32_t allocationCount = DxvkLocalAllocationCache::computePreferredAllocationCount(allocationSize);

    for (auto typeIndex : bit::BitMask(cache->m_memoryTypes)) {
      auto& memoryType = m_memTypes[typeIndex];

      // Initialize shared cache on demand only
      if (unlikely(!memoryType.sharedCache)) {
        std::unique_lock lock(m_mutex);

        if (!memoryType.sharedCache)
          memoryType.sharedCache = new DxvkSharedAllocationCache(this);
      }

      // Try to grab a list of allocations from the shared cache first. If
      // this succeeds, allocating several pages of memory is near instant.
      DxvkResourceAllocation* allocation = memoryType.sharedCache->getAllocationList(allocationSize);

      if (likely(allocation)) {
        allocation = cache->assignCache(allocationSize, allocation);
        freeCachedAllocations(allocation);
        return true;
      }

      // Fill cache with the preferred allocation count of this size category so
      // that subsequent allocations can be handled without locking the allocator.
      DxvkResourceAllocation* head = nullptr;
      DxvkResourceAllocation* tail = nullptr;

      std::unique_lock lock(m_mutex);
      auto& memoryPool = memoryType.mappedPool;

      while (allocationCount) {
        // Try to suballocate from existing chunks, but do not create
        // any new chunks. Let the regular code path handle that case
        // as necessary.
        int64_t address = memoryPool.alloc(allocationSize, requirements.alignment);

        if (address < 0)
          break;

        // Add allocation to the list and mark it as cacheable,
        // so it will get recycled as-is after use.
        allocation = createAllocation(memoryType, memoryPool,
          address, allocationSize, DxvkAllocationInfo());
        allocation->m_flags.set(DxvkAllocationFlag::CanCache);

        if (tail) {
          tail->m_nextCached = allocation;
          tail = allocation;
        } else {
          head = allocation;
          tail = allocation;
        }

        allocationCount--;
      }

      if (tail) {
        tail->m_nextCached = cache->assignCache(allocationSize, head);
        return true;
      }
    }

    return false;
  }


  void DxvkMemoryAllocator::getAllocationStatsForPool(
    const DxvkMemoryType&       type,
    const DxvkMemoryPool&       pool,
          DxvkMemoryAllocationStats& stats) {
    auto& typeStats = stats.memoryTypes[type.index];

    size_t first = stats.chunks.size();

    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      if (!pool.chunks[i].memory.memory)
        continue;

      typeStats.chunkCount += 1u;

      auto& chunkStats = stats.chunks.emplace_back();
      chunkStats.capacity = pool.chunks[i].memory.size;
      chunkStats.used = pool.pageAllocator.pagesUsed(i) * DxvkPageAllocator::PageSize;
      chunkStats.pageMaskOffset = stats.pageMasks.size();
      chunkStats.pageCount = pool.pageAllocator.pageCount(i);
      chunkStats.mapped = &pool == &type.mappedPool;
      chunkStats.active = pool.pageAllocator.chunkIsAvailable(i);
      chunkStats.cookie = pool.chunks[i].memory.cookie;

      size_t maskCount = (chunkStats.pageCount + 31u) / 32u;
      stats.pageMasks.resize(chunkStats.pageMaskOffset + maskCount);

      pool.pageAllocator.getPageAllocationMask(i, &stats.pageMasks[chunkStats.pageMaskOffset]);
    }

    std::sort(stats.chunks.begin() + first, stats.chunks.end(),
      [] (const DxvkMemoryChunkStats& a, const DxvkMemoryChunkStats& b) {
        return a.cookie < b.cookie;
      });
  }


  VkDeviceSize DxvkMemoryAllocator::determineMaxChunkSize(
    const DxvkMemoryType&       type,
          bool                  mappable) const {
    VkDeviceSize size = DxvkMemoryPool::MaxChunkSize;

    // Prefer smaller chunks for host-visible allocations in order to
    // reduce the amount of address space required. We compensate for
    // the smaller size by allowing more unused memory on these heaps.
    if (mappable)
      size /= env::is32BitHostPlatform() ? 16u : 4u;

    // Ensure that we can at least do 7  allocations to fill
    // the heap. Might be useful on systems with small BAR.
    while (MinAllocationsPerHeap * size > type.heap->properties.size)
      size /= 2u;

    // Always use at least the minimum chunk size
    return std::max(size, DxvkMemoryPool::MinChunkSize);
  }


  uint32_t DxvkMemoryAllocator::determineSparseMemoryTypes(
          DxvkDevice*           device) const {
    auto vk = device->vkd();

    VkMemoryRequirements2 requirements = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    uint32_t typeMask = ~0u;

    // Create sparse dummy buffer to find available memory types
    VkBufferCreateInfo bufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bufferInfo.flags        = VK_BUFFER_CREATE_SPARSE_BINDING_BIT
                            | VK_BUFFER_CREATE_SPARSE_ALIASED_BIT
                            | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;
    bufferInfo.size         = 65536;
    bufferInfo.usage        = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT
                            | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                            | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                            | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                            | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                            | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT
                            | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT
                            | VK_BUFFER_USAGE_TRANSFER_DST_BIT
                            | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    m_sharingModeInfo.fill(bufferInfo);

    if (getBufferMemoryRequirements(bufferInfo, requirements))
      typeMask &= requirements.memoryRequirements.memoryTypeBits;

    // Create sparse dummy image to find available memory types
    VkImageCreateInfo imageInfo = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    imageInfo.flags         = VK_IMAGE_CREATE_SPARSE_BINDING_BIT
                            | VK_IMAGE_CREATE_SPARSE_ALIASED_BIT
                            | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;
    imageInfo.imageType     = VK_IMAGE_TYPE_2D;
    imageInfo.format        = VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent        = { 256, 256, 1 };
    imageInfo.mipLevels     = 1;
    imageInfo.arrayLayers   = 1;
    imageInfo.samples       = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling        = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage         = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                            | VK_IMAGE_USAGE_SAMPLED_BIT
                            | VK_IMAGE_USAGE_STORAGE_BIT
                            | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                            | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    imageInfo.sharingMode   = VK_SHARING_MODE_EXCLUSIVE;

    if (getImageMemoryRequirements(imageInfo, requirements))
      typeMask &= requirements.memoryRequirements.memoryTypeBits;

    Logger::log(typeMask ? LogLevel::Info : LogLevel::Error,
      str::format("Memory type mask for sparse resources: 0x", std::hex, typeMask));
    return typeMask;
  }


  void DxvkMemoryAllocator::determineBufferUsageFlagsPerMemoryType() {
    VkBufferUsageFlags flags = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT
                             | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                             | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                             | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                             | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT
                             | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT
                             | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT
                             | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

    if (m_device->features().extTransformFeedback.transformFeedback) {
      flags |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT
            |  VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT;
    }

    // Check which individual flags are supported on each memory type. This is a
    // bit dodgy since the spec technically does not require a combination of flags
    // to be supported, but we need to be robust around buffer creation anyway.
    VkBufferCreateInfo bufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bufferInfo.size = 65536;
    m_sharingModeInfo.fill(bufferInfo);

    VkMemoryRequirements2 requirements = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };

    while (flags) {
      VkBufferCreateFlags flag = flags & -flags;

      bufferInfo.usage = flag
        | VK_BUFFER_USAGE_TRANSFER_DST_BIT
        | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

      if (getBufferMemoryRequirements(bufferInfo, requirements)) {
        uint32_t typeMask = requirements.memoryRequirements.memoryTypeBits;

        for (auto type : bit::BitMask(typeMask)) {
          if (type < m_memTypeCount)
            m_memTypes.at(type).bufferUsage |= bufferInfo.usage;
        }
      }

      flags &= ~flag;
    }

    // Figure out which memory types support descriptor heaps and set the device
    // address flag so that memory allocations correctly enable it too. Do not
    // set the descriptor heap usage flags themselves since we do not want any
    // non-descriptor allocation to enable those bits.
    VkBufferUsageFlags descriptorHeapUsage = 0u;

    if (m_device->canUseDescriptorHeap())
      descriptorHeapUsage |= DescriptorHeapUsage;

    if (m_device->canUseDescriptorBuffer())
      descriptorHeapUsage |= DescriptorBufferUsage;

    while (descriptorHeapUsage) {
      VkBufferCreateFlags flag = descriptorHeapUsage & -descriptorHeapUsage;

      bufferInfo.usage = flag
        | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT
        | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

      if (getBufferMemoryRequirements(bufferInfo, requirements)) {
        uint32_t typeMask = requirements.memoryRequirements.memoryTypeBits;

        for (auto type : bit::BitMask(typeMask)) {
          if (type < m_memTypeCount)
            m_memTypes.at(type).bufferUsage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        }
      }

      descriptorHeapUsage &= ~flag;
    }

    // Only use a minimal set of usage flags for the global buffer if the
    // full combination of flags is not supported for whatever reason.
    m_globalBufferUsageFlags = -1;
    m_globalBufferMemoryTypes = 0u;

    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      bufferInfo.usage = m_memTypes[i].bufferUsage;

      if (MinGlobalBufferUsage & ~bufferInfo.usage)
        continue;

      if (!getBufferMemoryRequirements(bufferInfo, requirements)
       || !(requirements.memoryRequirements.memoryTypeBits & (1u << i)))
        m_memTypes[i].bufferUsage &= MinGlobalBufferUsage;

      if (m_memTypes[i].bufferUsage) {
        m_globalBufferUsageFlags &= m_memTypes[i].bufferUsage;
        m_globalBufferMemoryTypes |= 1u << i;
      }
    }

    Logger::info(str::format("Memory type mask for buffer resources: "
      "0x", std::hex, m_globalBufferMemoryTypes, ", usage: 0x", m_globalBufferUsageFlags));
  }


  void DxvkMemoryAllocator::determineMemoryTypesWithPropertyFlags() {
    // Initialize look-up table for memory type masks based on required property
    // flags. This lets us avoid iterating over unsupported memory types
    for (uint32_t i = 0; i < m_memTypesByPropertyFlags.size(); i++) {
      VkMemoryPropertyFlags flags = VkMemoryPropertyFlags(i);

      uint32_t vidmemMask = 0u;
      uint32_t sysmemMask = 0u;

      for (uint32_t j = 0; j < m_memTypeCount; j++) {
        VkMemoryPropertyFlags typeFlags = m_memTypes[j].properties.propertyFlags;

        if ((typeFlags & flags) != flags)
          continue;

        if (typeFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
          vidmemMask |= 1u << j;
        else
          sysmemMask |= 1u << j;
      }

      // If a system memory type exists with the given properties, do not
      // include any device-local memory types. This way we won't ever pick
      // host-visible vram when explicitly trying to allocate system memory.
      m_memTypesByPropertyFlags[i] = sysmemMask ? sysmemMask : vidmemMask;
    }

    // If there is no cached coherent memory type, reuse the uncached
    // one. This is likely slow, but API front-ends are relying on it.
    uint32_t hostCachedIndex = uint32_t(
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
      VK_MEMORY_PROPERTY_HOST_CACHED_BIT);

    uint32_t hostCoherentIndex = uint32_t(
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    uint32_t hostVisibleVramIndex = uint32_t(
      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    // Handle obscure setups where cached memory is unavailable.
    if (!m_memTypesByPropertyFlags[hostCachedIndex])
      m_memTypesByPropertyFlags[hostCachedIndex] = m_memTypesByPropertyFlags[hostCoherentIndex];

    // If we zero mapped memory, we need good CPU memory bandwidth.
    // Prefer uncached system memory over HVV in that case.
    if (m_device->config().zeroMappedMemory)
      m_memTypesByPropertyFlags[hostVisibleVramIndex] = m_memTypesByPropertyFlags[hostCoherentIndex];

    // On tilers, we are likely running on an ARM system where uncached
    // stores are expected to be very slow. Always use cached memory
    // for mapped allocations.
    if (m_device->perfHints().preferCachedMemory) {
      m_memTypesByPropertyFlags[hostCoherentIndex] = m_memTypesByPropertyFlags[hostCachedIndex];
      m_memTypesByPropertyFlags[hostVisibleVramIndex] = m_memTypesByPropertyFlags[hostCachedIndex];
    }
  }


  DxvkMemoryStats DxvkMemoryAllocator::getMemoryStats(uint32_t heap) const {
    DxvkMemoryStats result = { };

    for (auto typeIndex : bit::BitMask(m_memHeaps[heap].memoryTypes)) {
      const auto& type = m_memTypes[typeIndex];

      result.memoryAllocated += type.stats.memoryAllocated;
      result.memoryUsed += type.stats.memoryUsed;
    }

    result.memoryBudget = m_memHeaps[heap].memoryBudget;
    return result;
  }


  void DxvkMemoryAllocator::getAllocationStats(DxvkMemoryAllocationStats& stats) {
    std::lock_guard<dxvk::mutex> lock(m_mutex);

    stats.chunks.clear();
    stats.pageMasks.clear();

    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      const auto& typeInfo = m_memTypes[i];
      auto& typeStats = stats.memoryTypes[i];

      typeStats.properties = typeInfo.properties;
      typeStats.allocated = typeInfo.stats.memoryAllocated;
      typeStats.used = typeInfo.stats.memoryUsed;
      typeStats.chunkIndex = stats.chunks.size();
      typeStats.chunkCount = 0u;

      getAllocationStatsForPool(typeInfo, typeInfo.devicePool, stats);
      getAllocationStatsForPool(typeInfo, typeInfo.mappedPool, stats);
    }
  }


  DxvkSharedAllocationCacheStats DxvkMemoryAllocator::getAllocationCacheStats() const {
    DxvkSharedAllocationCacheStats result = { };

    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      const auto& type = m_memTypes[i];

      if (type.sharedCache) {
        DxvkSharedAllocationCacheStats stats = type.sharedCache->getStats();
        result.requestCount += stats.requestCount;
        result.missCount += stats.missCount;
        result.size += stats.size;
      }
    }

    return result;
  }


  bool DxvkMemoryAllocator::getBufferMemoryRequirements(
    const VkBufferCreateInfo&     createInfo,
          VkMemoryRequirements2&  memoryRequirements) const {
    auto vk = m_device->vkd();

    VkDeviceBufferMemoryRequirements info = { VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS };
    info.pCreateInfo = &createInfo;

    vk->vkGetDeviceBufferMemoryRequirements(vk->device(), &info, &memoryRequirements);
    return true;
  }


  bool DxvkMemoryAllocator::getImageMemoryRequirements(
    const VkImageCreateInfo&      createInfo,
          VkMemoryRequirements2&  memoryRequirements) const {
    auto vk = m_device->vkd();

    VkDeviceImageMemoryRequirements info = { VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS };
    info.pCreateInfo = &createInfo;

    vk->vkGetDeviceImageMemoryRequirements(vk->device(), &info, &memoryRequirements);
    return true;
  }


  void DxvkMemoryAllocator::registerResource(
          DxvkPagedResource*          resource) {
    std::lock_guard lock(m_resourceMutex);
    m_resourceMap.emplace(resource->cookie(), resource);
  }


  void DxvkMemoryAllocator::unregisterResource(
          DxvkPagedResource*          resource) {
    std::lock_guard lock(m_resourceMutex);
    m_resourceMap.erase(resource->cookie());
  }


  void DxvkMemoryAllocator::requestMakeResident(
          DxvkPagedResource*          resource,
          DxvkAllocationModes         mode) {
    std::lock_guard lock(m_resourceMutex);
    m_relocations.addResource(resource, nullptr, mode, true);
  }


  void DxvkMemoryAllocator::lockResourceGpuAddress(
    const Rc<DxvkResourceAllocation>& allocation) {
    if (allocation->m_flags.test(DxvkAllocationFlag::CanMove)) {
      std::lock_guard lock(m_resourceMutex);
      allocation->m_flags.clr(DxvkAllocationFlag::CanMove);

      if (!allocation->m_flags.test(DxvkAllocationFlag::OwnsMemory) && !allocation->m_mapPtr) {
        uint32_t chunkIndex = allocation->m_address >> DxvkPageAllocator::ChunkAddressBits;
        allocation->m_type->devicePool.chunks[chunkIndex].canMove = false;
      }
    }
  }


  VkDeviceAddress DxvkMemoryAllocator::getBufferDeviceAddress(VkBuffer buffer) const {
    auto vk = m_device->vkd();

    VkBufferDeviceAddressInfo bdaInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
    bdaInfo.buffer = buffer;

    return vk->vkGetBufferDeviceAddress(vk->device(), &bdaInfo);
  }


  void DxvkMemoryAllocator::logMemoryError(const VkMemoryRequirements& req) const {
    std::stringstream sstr;
    sstr << "DxvkMemoryAllocator: Memory allocation failed" << std::endl
         << "  Size:      " << req.size << std::endl
         << "  Alignment: " << req.alignment << std::endl
         << "  Mem types: ";

    uint32_t memTypes = req.memoryTypeBits;

    while (memTypes) {
      uint32_t index = bit::tzcnt(memTypes);
      sstr << index;

      if ((memTypes &= memTypes - 1))
        sstr << ",";
      else
        sstr << std::endl;
    }

    Logger::err(sstr.str());
  }


  void DxvkMemoryAllocator::logResourceInfo(
    const VkBufferCreateInfo& info) const {
    VkBufferUsageFlags2 usage = info.usage;

    auto next = info.pNext;

    while (next) {
      VkBaseInStructure inStruct = {};
      std::memcpy(&inStruct, next, sizeof(inStruct));

      if (inStruct.sType == VK_STRUCTURE_TYPE_BUFFER_USAGE_FLAGS_2_CREATE_INFO)
        usage = reinterpret_cast<const VkBufferUsageFlags2CreateInfo*>(next)->usage;

      next = inStruct.pNext;
    }

    std::stringstream sstr;
    sstr << "DxvkMemoryAllocator: Buffer properties:" << std::endl
         << "  Size:      " << info.size << std::endl
         << "  Flags:     " << std::hex << info.flags << std::endl
         << "  Usage:     " << std::hex << usage << std::dec << std::endl;

    Logger::err(sstr.str());
  }


  void DxvkMemoryAllocator::logResourceInfo(
    const VkImageCreateInfo& info) const {
    VkExternalMemoryHandleTypeFlags handleTypes = 0u;

    auto next = info.pNext;

    while (next) {
      VkBaseInStructure inStruct = {};
      std::memcpy(&inStruct, next, sizeof(inStruct));

      if (inStruct.sType == VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO)
        handleTypes = reinterpret_cast<const VkExternalMemoryImageCreateInfo*>(next)->handleTypes;

      next = inStruct.pNext;
    }

    std::stringstream sstr;
    sstr << "DxvkMemoryAllocator: Image properties:" << std::endl
         << "  Size:      " << info.extent.width << "x" << info.extent.height << "x" << info.extent.depth << std::endl
         << "  Flags:     " << std::hex << info.flags << std::dec << std::endl
         << "  Format:    " << info.format << std::endl
         << "  Usage:     " << info.usage << std::endl
         << "  Handles:   " << std::hex << handleTypes << std::endl;

    Logger::err(sstr.str());
  }


  void DxvkMemoryAllocator::logMemoryStats() const {
    DxvkAdapterMemoryInfo memHeapInfo = m_device->adapter()->getMemoryHeapInfo();

    std::stringstream sstr;
    sstr << "Heap  Size (MiB)  Allocated   Used        Reserved    Budget" << std::endl;

    for (uint32_t i = 0; i < m_memHeapCount; i++) {
      DxvkMemoryStats stats = getMemoryStats(i);

      sstr << std::setw(2) << i << ":   "
           << std::setw(6) << (m_memHeaps[i].properties.size >> 20) << "      "
           << std::setw(6) << (stats.memoryAllocated >> 20) << "      "
           << std::setw(6) << (stats.memoryUsed >> 20) << "      ";

      if (m_device->features().extMemoryBudget) {
        sstr << std::setw(6) << (memHeapInfo.heaps[i].memoryAllocated >> 20) << "      "
             << std::setw(6) << (memHeapInfo.heaps[i].memoryBudget >> 20) << "      " << std::endl;
      } else {
        sstr << " n/a         n/a" << std::endl;
      }
    }

    Logger::err(sstr.str());
  }


  uint32_t DxvkMemoryAllocator::getMemoryTypeMask(
          VkMemoryPropertyFlags properties) const {
    uint32_t index = uint32_t(properties);
    uint32_t count = uint32_t(m_memTypesByPropertyFlags.size());

    if (likely(index < count))
      return m_memTypesByPropertyFlags[index];

    // If we get asked for uncommon memory properties, scan
    // memory types for the requested flags
    uint32_t mask = 0u;

    for (uint32_t i = 0u; i < m_memTypes.size(); i++) {
      if ((m_memTypes[i].properties.propertyFlags & properties) == properties)
        mask |= 1u << i;
    }

    if (!mask)
      mask = m_memTypesByPropertyFlags[index % count];

    return mask;
  }


  uint32_t DxvkMemoryAllocator::findGlobalBufferMemoryTypeMask(
          VkBufferUsageFlags    usage) const {
    // Iterate over all candidate memory types as a fallback in case
    // the device has memory types with limited buffer support.
    uint32_t mask = m_globalBufferMemoryTypes;

    for (auto typeIndex : bit::BitMask(mask)) {
      if (usage & ~m_memTypes[typeIndex].bufferUsage)
        mask ^= 1u << typeIndex;
    }

    return mask;
  }


  void DxvkMemoryAllocator::updateMemoryHeapBudgets() {
    if (!m_device->features().extMemoryBudget)
      return;

    VkDeviceSize maxBudget = m_device->config().maxMemoryBudget;

    VkPhysicalDeviceMemoryBudgetPropertiesEXT memBudget = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 memInfo = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &memBudget };

    auto vki = m_device->adapter()->vki();
    vki->vkGetPhysicalDeviceMemoryProperties2(m_device->adapter()->handle(), &memInfo);

    for (uint32_t i = 0; i < m_memHeapCount; i++) {
      if (memBudget.heapBudget[i]) {
        // Deduct driver-internal allocations from the resource budget
        VkDeviceSize allocated = getMemoryStats(i).memoryAllocated;

        VkDeviceSize internal = std::max(memBudget.heapUsage[i], allocated) - allocated;
                     internal = std::min(memBudget.heapBudget[i], internal);

        m_memHeaps[i].memoryBudget = std::min(memBudget.heapBudget[i] - internal, m_memHeaps[i].properties.size);

        if (m_memHeaps[i].properties.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
          // Keep a small amount of the budget unused. This avoids problematic behaviour
          // in some drivers when maxing out the budget, and allows small driver-internal
          // allocations to succeed while giving us time to evict more resources.
          VkDeviceSize reservedSize = std::clamp<VkDeviceSize>(m_memHeaps[i].properties.size / 100u, MinChunkSize, MaxChunkSize);
          m_memHeaps[i].memoryBudget -= std::min(reservedSize, m_memHeaps[i].memoryBudget);

          if (maxBudget)
            m_memHeaps[i].memoryBudget = std::min(m_memHeaps[i].memoryBudget, maxBudget);
        }
      }
    }
  }


  void DxvkMemoryAllocator::updateMemoryHeapStats(uint32_t heapIndex) {
    DxvkMemoryStats stats = getMemoryStats(heapIndex);

    m_device->notifyMemoryStats(heapIndex,
      stats.memoryAllocated - m_adapterHeapStats[heapIndex].memoryAllocated,
      stats.memoryUsed - m_adapterHeapStats[heapIndex].memoryUsed);

    m_adapterHeapStats[heapIndex] = stats;
  }


  void DxvkMemoryAllocator::moveDefragChunk(
          DxvkMemoryType&       type) {
    auto& pool = type.devicePool;

    // Ensure that we only process each chunk once
    uint32_t chunkIndex = std::exchange(pool.nextDefragChunk, ~0u);

    if (chunkIndex >= pool.chunks.size())
      return;

    // If the chunk has been revived in the meantime, we need
    // the memory and should not relocate any resources
    if (pool.pageAllocator.chunkIsAvailable(chunkIndex))
      return;

    // Set allocation modes depending pn whether the memory type
    // is a device-local type or a fallback system memory type.
    DxvkAllocationModes mode(DxvkAllocationMode::NoAllocation);

    if (type.properties.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
      mode.set(DxvkAllocationMode::NoFallback);
    else
      mode.set(DxvkAllocationMode::NoDeviceMemory);

    // Iterate over the chunk's allocation list and look up resources
    std::unique_lock lock(m_resourceMutex);

    for (auto a : pool.chunks[chunkIndex].allocations) {
      // If we can't find the resource by its cookie, it has probably
      // already been destroyed. This is fine since the allocation will
      // likely get freed soon anyway.
      auto entry = m_resourceMap.find(a->m_resourceCookie.load(std::memory_order_relaxed));

      if (entry == m_resourceMap.end())
        continue;

      // Same if there are no external references. There is a small chance
      // that we pick up a newly created resource here that has no public
      // references yet, but skipping that will not affect correctness.
      auto resource = entry->second->tryAcquire();

      if (!resource)
        continue;

      // Acquired the resource, add it to the relocation list.
      m_relocations.addResource(std::move(resource), a, mode, false);
    }
  }


  void DxvkMemoryAllocator::pickDefragChunk(
          DxvkMemoryType&       type) {
    auto& pool = type.devicePool;

    if (pool.chunks.empty())
      return;

    // Only engage defragmentation at all if we have a significant
    // amount of memory wasted, or if we're under memory pressure.
    auto heapStats = getMemoryStats(type.heap->index);

    if (heapStats.memoryAllocated <= heapStats.memoryBudget) {
      uint32_t pagesTotal = 0u;
      uint32_t pagesUsed = 0u;

      for (uint32_t i = 0; i < pool.chunks.size(); i++) {
        uint32_t used = pool.pageAllocator.pagesUsed(i);

        if (used) {
          pagesUsed += used;
          pagesTotal += pool.pageAllocator.pageCount(i);
        }
      }

      uint32_t pagesPerChunk = pool.nextChunkSize / DxvkPageAllocator::PageSize;

      // Allow for more "wasted" system memory since it's usually less of an issue
      uint32_t tolerance = (type.heap->properties.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
        ? pagesUsed / 8u
        : pagesUsed / 3u;

      if (pagesUsed + tolerance + pagesPerChunk >= pagesTotal)
        return;
    }

    // Find live chunk with the lowest number of pages used. Skip
    // empty chunks since the goal here is to turn a used chunk
    // into an empty one.
    uint32_t chunkIndex = 0u;
    uint32_t chunkPages = 0u;

    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      // Mark any empty chunk as dead for now as well so that we don't
      // keep moving resources between multiple otherwise unused chunks
      uint32_t pagesUsed = pool.pageAllocator.pagesUsed(i);

      if (!pagesUsed) {
        pool.pageAllocator.killChunk(i);
        continue;
      }

      // Move on if the chunk cannot be relocated anyway
      if (!pool.chunks[i].canMove)
        continue;

      // If there's a non-empty chunk already marked as dead and we haven't
      // finished moving resources around yet, killing another chunk would
      // do more harm than good so wait for that to finish first.
      if (!pool.pageAllocator.chunkIsAvailable(i)) {
        if (!m_relocations.empty())
          return;
        continue;
      }

      if (!chunkPages || pagesUsed < chunkPages) {
        chunkIndex = i;
        chunkPages = pagesUsed;
      }
    }

    if (!chunkPages)
      return;

    // Check if the remaining chunks in the pool have sufficient free space.
    // This is not a strong guarantee that relocation will succeed, but the
    // chance is reasonably high.
    uint32_t freePages = 0u;

    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      uint32_t pagesUsed = pool.pageAllocator.pagesUsed(i);
      uint32_t pageCount = pool.pageAllocator.pageCount(i);

      if (pagesUsed && pool.pageAllocator.chunkIsAvailable(i) && i != chunkIndex)
        freePages += pageCount - pagesUsed;
    }

    if (2u * freePages < 3u * chunkPages)
      return;

    // We only want one non-empty dead chunk at a time in order to prevent
    // situations where defragmation locks itself up in a suboptimal state.
    // If we already have a dead chunk with a resource that cannot be moved,
    // revive it and mark the newly selected one instead so that it can be
    // moved into the previously dead chunk.
    for (uint32_t i = 0; i < pool.chunks.size(); i++) {
      if (!pool.pageAllocator.chunkIsAvailable(i) && pool.pageAllocator.pagesUsed(i))
        pool.pageAllocator.reviveChunk(i);
    }

    // Mark the chunk as dead. If it does not subsequently get reactivated
    // because the game is loading more resources, the next worker iteration
    // will queue all live resources for relocation.
    pool.pageAllocator.killChunk(chunkIndex);
    pool.nextDefragChunk = chunkIndex;
  }


  void DxvkMemoryAllocator::evictResources(
          DxvkMemoryType&       type) {
    auto& pool = type.devicePool;

    // Doing this on integrated graphics would be harmful, so don't
    if (pool.chunks.empty() || !type.heap->enforceBudget)
      return;

    // If we're within budget with some headroom already, don't evict
    // anything as we're likely able to service subsequent allocations.
    DxvkMemoryStats heapStats = getMemoryStats(type.heap->index);

    if (heapStats.memoryAllocated + pool.maxChunkSize < heapStats.memoryBudget)
      return;

    // If there's an empty chunk of the maximum allowed size, there's
    // no real point in evicting anything either since new allocations
    // can just go there.
    for (uint32_t i = 0u; i < pool.chunks.size(); i++) {
      if (!pool.pageAllocator.pagesUsed(i) && pool.chunks[i].memory.size == pool.maxChunkSize)
        return;
    }

    // Check the old previous chunk to evict unused resources right
    // away, and then advance to the next available chunk if possible
    small_vector<uint32_t, 2u> chunkIndices;
    chunkIndices.push_back(pool.nextEvictChunk);

    pool.nextEvictChunk += 1u;
    pool.nextEvictChunk %= (pool.chunks.size() + 1u);

    chunkIndices.push_back(pool.nextEvictChunk);

    std::optional<uint32_t> evictedChunk;

    for (auto chunkIndex : chunkIndices) {
      std::unique_lock lock(m_resourceMutex);

      bool isDedicatedAllocationList = chunkIndex >= pool.chunks.size();

      const auto& allocationList = isDedicatedAllocationList
        ? type.dedicatedAllocations
        : pool.chunks[chunkIndex].allocations;

      // Scan resources and mark everything for eviction. If a demoted
      // resource hasn't been reactivated, evict it to system memory.
      VkDeviceSize memoryEvicted = 0u;

      for (auto a : allocationList) {
        if (!a->flags().test(DxvkAllocationFlag::CanMove)
         || a->getMemoryInfo().size > pool.maxChunkSize)
          continue;

        // Look up resource by its cookie
        auto entry = m_resourceMap.find(a->m_resourceCookie.load(std::memory_order_relaxed));

        if (entry == m_resourceMap.end())
          continue;

        // Try to acquire resource and request its eviction
        auto resource = entry->second->tryAcquire();

        if (!resource)
          continue;

        if (resource->requestEviction()) {
          if (m_relocations.addResource(std::move(resource), a, DxvkAllocationMode::NoDeviceMemory, true))
            memoryEvicted += a->getMemoryInfo().size;
        }

        if (isDedicatedAllocationList && memoryEvicted >= pool.maxChunkSize)
          break;
      }

      if (memoryEvicted && !evictedChunk && !isDedicatedAllocationList)
        evictedChunk = std::make_optional(chunkIndex);
    }

    // Relocate resource in the chunk we evicted from, and override any
    // chunk that defragmentation may have picked. This greatly reduces
    // fragmentation caused evicting a subset of resources from the chunk.
    if (evictedChunk) {
      pool.pageAllocator.killChunk(*evictedChunk);
      pool.nextDefragChunk = *evictedChunk;

      for (uint32_t i = 0u; i < pool.chunks.size(); i++) {
        if (i != *evictedChunk && pool.pageAllocator.pagesUsed(i))
          pool.pageAllocator.reviveChunk(i);
      }

      moveDefragChunk(type);
    }
  }


  void DxvkMemoryAllocator::performTimedTasks() {
    static constexpr auto Interval = std::chrono::milliseconds(500u);

    // This function shouldn't be called concurrently, so checking and
    // updating the deadline is fine without taking the global lock
    auto currentTime = high_resolution_clock::now();

    if (m_taskDeadline != high_resolution_clock::time_point()
     && m_taskDeadline > currentTime)
      return;

    if (m_taskDeadline == high_resolution_clock::time_point()
     || m_taskDeadline + Interval <= currentTime)
      m_taskDeadline = currentTime + Interval;
    else
      m_taskDeadline = m_taskDeadline + Interval;

    std::unique_lock lock(m_mutex);
    performTimedTasksLocked(currentTime);
  }


  void DxvkMemoryAllocator::performTimedTasksLocked(high_resolution_clock::time_point currentTime) {
    // Re-query current memory budgets
    updateMemoryHeapBudgets();

    // Periodically free unused memory chunks and update
    // memory allocation statistics for the adapter.
    for (uint32_t i = 0; i < m_memHeapCount; i++)
      freeEmptyChunksInHeap(m_memHeaps[i], 0, currentTime);

    // Periodically clean up unused cached allocations
    for (uint32_t i = 0; i < m_memTypeCount; i++) {
      if (m_memTypes[i].sharedCache)
        m_memTypes[i].sharedCache->cleanupUnusedFromLockedAllocator(currentTime);
    }

    if (enableDefrag()) {
      // Periodically defragment device-local memory types. We cannot
      // do anything about mapped allocations since we rely on pointer
      // stability there.
      for (uint32_t i = 0; i < m_memTypeCount; i++) {
        moveDefragChunk(m_memTypes[i]);
        pickDefragChunk(m_memTypes[i]);

        if (m_memTypes[i].properties.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
          evictResources(m_memTypes[i]);
      }
    }
  }


  bool DxvkMemoryAllocator::enableDefrag() const {
    auto option = m_device->config().enableMemoryDefrag;

    if (option == Tristate::Auto) {
      // For unknown reasons, defragmentation seems to break Genshin Impact and
      // possibly other games on ANV while working fine on other drivers even in
      // a stress-test scenario, see https://github.com/doitsujin/dxvk/issues/4395.
      // This issue does not seem to affect Battlemage GPUs, which have a minimum
      // reported subgroup size of 16 as opposed to 8.
      if (m_device->adapter()->matchesDriver(VK_DRIVER_ID_INTEL_OPEN_SOURCE_MESA))
        return m_device->properties().vk13.minSubgroupSize >= 16u;

      return true;
    } else {
      return option == Tristate::True;
    }
  }


  bool DxvkMemoryAllocator::nextChainIsSharedResource(const void* next) {
    VkBaseInStructure structure = {};
    structure.pNext = reinterpret_cast<const VkBaseInStructure*>(next);

    while (structure.pNext) {
      std::memcpy(&structure, structure.pNext, sizeof(structure));

      if (structure.sType != VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO
       && structure.sType != VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO
       && structure.sType != VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT)
        return true;
    }

    return false;
  }

}

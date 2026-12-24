#pragma once

#include <mutex>

#include "dxvk_bind_mask.h"
#include "dxvk_constant_state.h"
#include "dxvk_graphics_state.h"
#include "dxvk_pipelayout.h"
#include "dxvk_renderpass.h"
#include "dxvk_shader.h"
#include "dxvk_stats.h"

namespace dxvk {
  
  class DxvkDevice;
  class DxvkPipelineManager;
  class DxvkPipelineWorkers;

  struct DxvkGraphicsPipelineShaders;
  struct DxvkPipelineStats;

  /**
   * \brief Flags that describe pipeline properties
   */
  enum class DxvkGraphicsPipelineFlag {
    HasRasterizerDiscard,
    HasTransformFeedback,
    HasStorageDescriptors,
    HasSampleRateShading,
    HasSampleMaskExport,
    HasLayerExport,
    UnrollMergedDraws,
  };

  using DxvkGraphicsPipelineFlags = Flags<DxvkGraphicsPipelineFlag>;


  /**
   * \brief Vertex input info for graphics pipelines
   *
   * Can be used to compile dedicated pipeline objects for use
   * in a graphics pipeline library, or as part of the data
   * required to compile a full graphics pipeline.
   */
  struct DxvkGraphicsPipelineVertexInputState {
    DxvkGraphicsPipelineVertexInputState();

    DxvkGraphicsPipelineVertexInputState(
      const DxvkDevice*                     device,
      const DxvkGraphicsPipelineStateInfo&  state,
      const DxvkGraphicsPipelineShaders&    shaders);

    VkPipelineInputAssemblyStateCreateInfo          iaInfo        = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineVertexInputStateCreateInfo            viInfo        = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineVertexInputDivisorStateCreateInfoEXT  viDivisorInfo = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT };

    std::array<VkVertexInputBindingDescription,           MaxNumVertexBindings>   viBindings    = { };
    std::array<VkVertexInputBindingDivisorDescriptionEXT, MaxNumVertexBindings>   viDivisors    = { };
    std::array<VkVertexInputAttributeDescription,         MaxNumVertexAttributes> viAttributes  = { };

    VkBool32 viUseDynamicVertexStrides = VK_FALSE;

    bool eq(const DxvkGraphicsPipelineVertexInputState& other) const;

    size_t hash() const;
  };


  /**
   * \brief Vertex input pipeline library
   *
   * Creates a Vulkan pipeline object for a
   * given vertex input state vector.
   */
  class DxvkGraphicsPipelineVertexInputLibrary {

  public:

    DxvkGraphicsPipelineVertexInputLibrary(
            DxvkDevice*                           device,
      const DxvkGraphicsPipelineVertexInputState& state);

    ~DxvkGraphicsPipelineVertexInputLibrary();

    VkPipeline getHandle() const {
      return m_pipeline;
    }

  private:

    DxvkDevice* m_device;
    VkPipeline  m_pipeline;

  };


  /**
   * \brief Fragment output info for graphics pipelines
   *
   * Can be used to compile dedicated pipeline objects for use
   * in a graphics pipeline library, or as part of the data
   * required to compile a full graphics pipeline.
   */
  struct DxvkGraphicsPipelineFragmentOutputState {
    DxvkGraphicsPipelineFragmentOutputState();

    DxvkGraphicsPipelineFragmentOutputState(
      const DxvkDevice*                     device,
      const DxvkGraphicsPipelineStateInfo&  state,
      const DxvkGraphicsPipelineShaders&    shaders);

    VkPipelineRenderingCreateInfo                   rtInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
    VkPipelineColorBlendStateCreateInfo             cbInfo = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo            msInfo = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkAttachmentSampleCountInfoNV                   rtSamples = { VK_STRUCTURE_TYPE_ATTACHMENT_SAMPLE_COUNT_INFO_NV };

    VkSampleMask                                    msSampleMask               = 0u;
    VkBool32                                        cbUseDynamicBlendConstants = VK_FALSE;
    VkBool32                                        cbUseDynamicAlphaToCoverage = VK_FALSE;

    std::array<VkPipelineColorBlendAttachmentState, MaxNumRenderTargets> cbAttachments  = { };
    std::array<VkFormat,                            MaxNumRenderTargets> rtColorFormats = { };
    std::array<VkSampleCountFlagBits,               MaxNumRenderTargets> rtSampleCounts = { };

    VkImageAspectFlags                              feedbackLoop = 0u;

    bool eq(const DxvkGraphicsPipelineFragmentOutputState& other) const;

    size_t hash() const;
  };


  /**
   * \brief Vertex input pipeline library
   *
   * Creates a Vulkan pipeline object for a
   * given vertex input state vector.
   */
  class DxvkGraphicsPipelineFragmentOutputLibrary {

  public:

    DxvkGraphicsPipelineFragmentOutputLibrary(
            DxvkDevice*                               device,
      const DxvkGraphicsPipelineFragmentOutputState&  state);

    ~DxvkGraphicsPipelineFragmentOutputLibrary();

    VkPipeline getHandle() const {
      return m_pipeline;
    }

  private:

    DxvkDevice* m_device;
    VkPipeline  m_pipeline;

  };


  /**
   * \brief Pre-rasterization info for graphics pipelines
   *
   * Can only be used when compiling full graphics pipelines
   * when all pipeline state is known.
   */
  struct DxvkGraphicsPipelinePreRasterizationState {
    DxvkGraphicsPipelinePreRasterizationState();

    DxvkGraphicsPipelinePreRasterizationState(
      const DxvkDevice*                     device,
      const DxvkGraphicsPipelineStateInfo&  state,
      const DxvkGraphicsPipelineShaders&    shaders);

    VkPipelineViewportStateCreateInfo                     vpInfo              = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineTessellationStateCreateInfo                 tsInfo              = { VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo                rsInfo              = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineRasterizationDepthClipStateCreateInfoEXT    rsDepthClipInfo     = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT };
    VkPipelineRasterizationStateStreamCreateInfoEXT       rsXfbStreamInfo     = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_STREAM_CREATE_INFO_EXT };
    VkPipelineRasterizationConservativeStateCreateInfoEXT rsConservativeInfo  = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_CONSERVATIVE_STATE_CREATE_INFO_EXT };
    VkPipelineRasterizationLineStateCreateInfoEXT         rsLineInfo          = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_EXT };

    bool eq(const DxvkGraphicsPipelinePreRasterizationState& other) const;

    size_t hash() const;

    static bool isLineRendering(
      const DxvkGraphicsPipelineShaders&    shaders,
      const DxvkGraphicsPipelineStateInfo&  state);

  };


  /**
   * \brief Fragment shader state info for graphics pipelines
   *
   * Can only be used when compiling full graphics pipelines
   * when all pipeline state is known.
   */
  struct DxvkGraphicsPipelineFragmentShaderState {
    DxvkGraphicsPipelineFragmentShaderState();

    DxvkGraphicsPipelineFragmentShaderState(
      const DxvkDevice*                     device,
      const DxvkGraphicsPipelineStateInfo&  state);

    VkPipelineDepthStencilStateCreateInfo           dsInfo = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };

    bool eq(const DxvkGraphicsPipelineFragmentShaderState& other) const;

    size_t hash() const;
  };


  /**
   * \brief Dynamic state for graphics pipelines
   *
   */
  struct DxvkGraphicsPipelineDynamicState {
    DxvkGraphicsPipelineDynamicState();

    DxvkGraphicsPipelineDynamicState(
      const DxvkDevice*                     device,
      const DxvkGraphicsPipelineStateInfo&  state,
      const DxvkGraphicsPipelineShaders&    shaders);

    VkPipelineDynamicStateCreateInfo  dyInfo    = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    std::array<VkDynamicState, 20>    dyStates  = { };

    bool eq(const DxvkGraphicsPipelineDynamicState& other) const;

    size_t hash() const;
  };


  /**
   * \brief Shader create info state for graphics pipelines
   *
   * Can only be used when all pipeline state is known.
   */
  struct DxvkGraphicsPipelineShaderState {
    DxvkGraphicsPipelineShaderState();

    DxvkGraphicsPipelineShaderState(
      const DxvkGraphicsPipelineShaders&    shaders,
      const DxvkGraphicsPipelineStateInfo&  state);

    DxvkShaderLinkage vsInfo;
    DxvkShaderLinkage tcsInfo;
    DxvkShaderLinkage tesInfo;
    DxvkShaderLinkage gsInfo;
    DxvkShaderLinkage fsInfo;

    bool eq(const DxvkGraphicsPipelineShaderState& other) const;

    size_t hash() const;

  private:

    DxvkShaderLinkage getLinkage(
      const DxvkGraphicsPipelineShaders&    shaders,
      const Rc<DxvkShader>&                 shader,
      const DxvkGraphicsPipelineStateInfo&  state);

    Rc<DxvkShader> getPrevStageShader(
      const DxvkGraphicsPipelineShaders&    shaders,
      const VkShaderStageFlagBits           stage);

  };


  /**
   * \brief Specialization constant state for pipelines
   *
   * Can only be used when all pipeline state is known.
   */
  struct DxvkPipelineSpecConstantState {
    DxvkPipelineSpecConstantState();

    DxvkPipelineSpecConstantState(
            uint32_t                        mask,
      const DxvkScInfo&                     state);

    VkSpecializationInfo                                            scInfo         = { };
    std::array<VkSpecializationMapEntry,  MaxNumSpecConstants + 1>  scConstantMap  = { };
    std::array<uint32_t,                  MaxNumSpecConstants + 1>  scConstantData = { };

    bool eq(const DxvkPipelineSpecConstantState& other) const;

    size_t hash() const;

  private:

    void addConstant(uint32_t id, uint32_t value);

  };


  /**
   * \brief Shaders used in graphics pipelines
   */
  struct DxvkGraphicsPipelineShaders {
    Rc<DxvkShader> vs;
    Rc<DxvkShader> tcs;
    Rc<DxvkShader> tes;
    Rc<DxvkShader> gs;
    Rc<DxvkShader> fs;

    bool eq(const DxvkGraphicsPipelineShaders& other) const {
      return vs == other.vs && tcs == other.tcs
          && tes == other.tes && gs == other.gs
          && fs == other.fs;
    }

    size_t hash() const {
      DxvkHashState state;
      state.add(DxvkShader::getCookie(vs));
      state.add(DxvkShader::getCookie(tcs));
      state.add(DxvkShader::getCookie(tes));
      state.add(DxvkShader::getCookie(gs));
      state.add(DxvkShader::getCookie(fs));
      return state;
    }

    bool validate() const {
      return validateShaderType(vs, VK_SHADER_STAGE_VERTEX_BIT)
          && validateShaderType(tcs, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT)
          && validateShaderType(tes, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT)
          && validateShaderType(gs, VK_SHADER_STAGE_GEOMETRY_BIT)
          && validateShaderType(fs, VK_SHADER_STAGE_FRAGMENT_BIT);
    }

    DxvkShader* getLastPreRaster() const {
      if (gs)  return gs.ptr();
      if (tes) return tes.ptr();
      return vs.ptr();
    }

    bool hasRasterizerDiscard() const {
      auto last = getLastPreRaster();

      if (last) {
        if (!last->metadata().flags.test(DxvkShaderFlag::ExportsPosition))
          return true;

        if (last->metadata().stage == VK_SHADER_STAGE_GEOMETRY_BIT
         && last->metadata().rasterizedStream < 0)
          return true;
      }

      return false;
    }

    static bool validateShaderType(const Rc<DxvkShader>& shader, VkShaderStageFlagBits stage) {
      return shader == nullptr || shader->metadata().stage == stage;
    }
  };


  /**
   * \brief Graphics pipeline type
   */
  enum class DxvkGraphicsPipelineType : uint32_t {
    BasePipeline = 0, ///< Unoptimized pipeline using graphics pipeline libraries
    FastPipeline = 1, ///< Monolithic pipeline with less dynamic state
  };


  /**
   * \brief Graphics pipeline handle
   */
  struct DxvkGraphicsPipelineHandle {
    VkPipeline                handle      = VK_NULL_HANDLE;
    DxvkGraphicsPipelineType  type        = DxvkGraphicsPipelineType::FastPipeline;
    DxvkAttachmentMask        attachments = { };
  };


  /**
   * \brief Graphics pipeline instance
   * 
   * Stores a state vector and the
   * corresponding pipeline handle.
   */
  struct DxvkGraphicsPipelineInstance {
    DxvkGraphicsPipelineInstance() { }
    DxvkGraphicsPipelineInstance(
            VkPipeline                      baseHandle_,
            VkPipeline                      fastHandle_,
            DxvkAttachmentMask              attachments_)
    : baseHandle  (baseHandle_),
      fastHandle  (fastHandle_),
      isCompiling (fastHandle_ != VK_NULL_HANDLE),
      attachments (attachments_) { }

    std::atomic<VkPipeline>       baseHandle  = { VK_NULL_HANDLE };
    std::atomic<VkPipeline>       fastHandle  = { VK_NULL_HANDLE };
    std::atomic<VkBool32>         isCompiling = { VK_FALSE };
    DxvkAttachmentMask            attachments = { };

    DxvkGraphicsPipelineHandle getHandle() const {
      // Find a pipeline handle to use. If no optimized pipeline has
      // been compiled yet, use the slower base pipeline instead.
      DxvkGraphicsPipelineHandle result;
      result.handle = fastHandle.load();
      result.type = DxvkGraphicsPipelineType::FastPipeline;
      result.attachments = attachments;

      if (likely(result.handle))
        return result;

      result.handle = baseHandle.load();
      result.type = DxvkGraphicsPipelineType::BasePipeline;
      return result;
    }
  };


  /**
   * \brief Base instance key
   *
   * Stores the libraries and arguments used to
   * compile a base pipeline.
   */
  struct DxvkGraphicsPipelineBaseInstanceKey {
    const DxvkGraphicsPipelineVertexInputLibrary*     viLibrary = nullptr;
    const DxvkGraphicsPipelineFragmentOutputLibrary*  foLibrary = nullptr;

    bool eq(const DxvkGraphicsPipelineBaseInstanceKey& other) const {
      return viLibrary == other.viLibrary
          && foLibrary == other.foLibrary;
    }

    size_t hash() const {
      DxvkHashState hash;
      hash.add(reinterpret_cast<uintptr_t>(viLibrary));
      hash.add(reinterpret_cast<uintptr_t>(foLibrary));
      return hash;
    }
  };


  /**
   * \brief Fast instance key
   *
   * Stores pipeline state used to compile an
   * optimized pipeline.
   */
  struct DxvkGraphicsPipelineFastInstanceKey {
    DxvkGraphicsPipelineFastInstanceKey() { }

    DxvkGraphicsPipelineFastInstanceKey(
            DxvkDevice*                       device,
      const DxvkGraphicsPipelineShaders&      shaders,
      const DxvkGraphicsPipelineStateInfo&    state,
            uint32_t                          specConstantMask)
    : shState(shaders, state),
      dyState(device, state, shaders),
      viState(device, state, shaders),
      prState(device, state, shaders),
      fsState(device, state),
      foState(device, state, shaders),
      scState(specConstantMask, state.sc) { }

    DxvkGraphicsPipelineShaderState           shState;
    DxvkGraphicsPipelineDynamicState          dyState;
    DxvkGraphicsPipelineVertexInputState      viState;
    DxvkGraphicsPipelinePreRasterizationState prState;
    DxvkGraphicsPipelineFragmentShaderState   fsState;
    DxvkGraphicsPipelineFragmentOutputState   foState;
    DxvkPipelineSpecConstantState             scState;

    bool eq(const DxvkGraphicsPipelineFastInstanceKey& other) const {
      return shState.eq(other.shState)
          && dyState.eq(other.dyState)
          && viState.eq(other.viState)
          && prState.eq(other.prState)
          && fsState.eq(other.fsState)
          && foState.eq(other.foState)
          && scState.eq(other.scState);
    }

    size_t hash() const {
      DxvkHashState hash;
      hash.add(shState.hash());
      hash.add(dyState.hash());
      hash.add(viState.hash());
      hash.add(prState.hash());
      hash.add(fsState.hash());
      hash.add(foState.hash());
      hash.add(scState.hash());
      return hash;
    }
  };


  /**
   * \brief Fast instance object
   *
   * Stores the pipeline handle, as well as the compile status. Can
   * be accessed from multiple threads concurrently. A status of
   * VK_NOT_READY indicates that pipeline compilation is still in
   * progress on another thread.
   */
  struct DxvkGraphicsPipelineFastInstanceObject {
    DxvkGraphicsPipelineFastInstanceObject() = default;
    DxvkGraphicsPipelineFastInstanceObject(VkResult s, VkPipeline p)
    : pipeline(p), status(s) { }

    VkPipeline pipeline = VK_NULL_HANDLE;
    std::atomic<VkResult> status = { VK_NOT_READY };
  };


  /**
   * \brief Graphics pipeline
   * 
   * Stores the pipeline layout as well as methods to
   * recompile the graphics pipeline against a given
   * pipeline state vector.
   */
  class DxvkGraphicsPipeline {
    
  public:
    
    DxvkGraphicsPipeline(
            DxvkDevice*                 device,
            DxvkPipelineManager*        pipeMgr,
            DxvkGraphicsPipelineShaders shaders,
            DxvkShaderPipelineLibrary*  vsLibrary,
            DxvkShaderPipelineLibrary*  fsLibrary);

    ~DxvkGraphicsPipeline();

    /**
     * \brief Shaders used by the pipeline
     * \returns Shaders used by the pipeline
     */
    const DxvkGraphicsPipelineShaders& shaders() const {
      return m_shaders;
    }
    
    /**
     * \brief Returns graphics pipeline flags
     * \returns Graphics pipeline property flags
     */
    DxvkGraphicsPipelineFlags flags() const {
      return m_flags;
    }
    
    /**
     * \brief Queries pipeline layout
     * \returns Pipeline layout
     */
    const DxvkPipelineBindings* getLayout() const {
      return &m_layout;
    }

    /**
     * \brief Queries spec constant mask
     *
     * This only includes user spec constants.
     * \returns Bit mask of used spec constants
     */
    uint32_t getSpecConstantMask() const {
      constexpr uint32_t globalMask = (1u << MaxNumSpecConstants) - 1;
      return m_specConstantMask & globalMask;
    }

    /**
     * \brief Queries global resource barrier
     *
     * Returns the stages that can access resources in this
     * pipeline with the given pipeline state, as well as
     * the ways in which resources are accessed. This does
     * not include render targets. The barrier is meant to
     * be executed after the render pass.
     * \returns Global barrier
     */
    DxvkGlobalPipelineBarrier getGlobalBarrier(
      const DxvkGraphicsPipelineStateInfo&    state) const;

    /**
     * \brief Pipeline handle
     * 
     * Retrieves a pipeline handle for the given pipeline
     * state. If necessary, a new pipeline will be created.
     * \param [in] state Pipeline state vector
     * \returns Pipeline handle and handle type
     */
    DxvkGraphicsPipelineHandle getPipelineHandle(
      const DxvkGraphicsPipelineStateInfo&    state);
    
    /**
     * \brief Compiles a pipeline
     * 
     * Asynchronously compiles the given pipeline
     * and stores the result for future use.
     * \param [in] state Pipeline state vector
     */
    void compilePipeline(
      const DxvkGraphicsPipelineStateInfo&    state);

    /**
     * \brief Acquires the pipeline
     *
     * Increments the use count by one and prevents any Vulkan
     * pipelines from being destroyed. Must be called before
     * \ref getPipelineHandle or \ref compilePipeline.
     */
    void acquirePipeline();

    /**
     * \brief Releases the pipeline
     *
     * Decrements the use count by one. If the counter reaches
     * zero, any Vulkan pipeline objects may be destroyed.
     */
    void releasePipeline();

    /**
     * \brief Queries debug name for the pipeline
     *
     * The pipeline debug name contains the debug name of
     * each shader included in the pipeline.
     * \returns Pipeline debug name
     */
    const char* debugName() const {
      return m_debugName.c_str();
    }

  private:

    DxvkDevice*                 m_device;    
    DxvkPipelineManager*        m_manager;
    DxvkPipelineWorkers*        m_workers;
    DxvkPipelineStats*          m_stats;

    DxvkGraphicsPipelineShaders m_shaders;
    DxvkPipelineBindings        m_layout;
    DxvkGlobalPipelineBarrier   m_barrier;
    DxvkGraphicsPipelineFlags   m_flags = {};

    DxvkShaderPipelineLibrary*  m_vsLibrary;
    DxvkShaderPipelineLibrary*  m_fsLibrary;

    uint32_t m_vsIn  = 0;
    uint32_t m_fsOut = 0;

    uint32_t m_specConstantMask = 0;

    std::string m_debugName;

    alignas(CACHE_LINE_SIZE)
    dxvk::mutex                                   m_mutex;
    DxvkPipelineVariantTable<
      DxvkGraphicsPipelineStateInfo,
      DxvkGraphicsPipelineInstance>               m_pipelines;
    uint32_t                                      m_useCount = 0;

    std::unordered_map<
      DxvkGraphicsPipelineBaseInstanceKey,
      VkPipeline, DxvkHash, DxvkEq>               m_basePipelines;

    alignas(CACHE_LINE_SIZE)
    dxvk::mutex                                   m_fastMutex;
    std::unordered_map<
      DxvkGraphicsPipelineFastInstanceKey,
      DxvkGraphicsPipelineFastInstanceObject,
      DxvkHash, DxvkEq> m_fastPipelines;

    DxvkGraphicsPipelineInstance* createInstance(
      const DxvkGraphicsPipelineStateInfo& state,
            bool                           doCreateBasePipeline);
    
    DxvkGraphicsPipelineInstance* findInstance(
      const DxvkGraphicsPipelineStateInfo& state);

    bool canCreateBasePipeline(
      const DxvkGraphicsPipelineStateInfo& state) const;

    VkPipeline getBasePipeline(
      const DxvkGraphicsPipelineStateInfo& state);

    VkPipeline createBasePipeline(
      const DxvkGraphicsPipelineBaseInstanceKey& key) const;
    
    VkPipeline getOptimizedPipeline(
      const DxvkGraphicsPipelineStateInfo& state);

    std::pair<VkResult, VkPipeline> createOptimizedPipeline(
      const DxvkGraphicsPipelineFastInstanceKey& key) const;

    void destroyBasePipelines();

    void destroyOptimizedPipelines();

    void destroyVulkanPipeline(
            VkPipeline                    pipeline) const;

    SpirvCodeBuffer getShaderCode(
            DxvkShader&                   shader,
      const DxvkShaderLinkage&            linkage) const;

    uint32_t computeSpecConstantMask() const;

    DxvkAttachmentMask computeAttachmentMask(
      const DxvkGraphicsPipelineStateInfo& state) const;

    bool validatePipelineState(
      const DxvkGraphicsPipelineStateInfo& state,
            bool                           trusted) const;

    DxvkPipelineLayoutBuilder buildPipelineLayout() const;

    void logPipelineState(
            LogLevel                       level,
      const DxvkGraphicsPipelineStateInfo& state) const;

    std::string createDebugName() const;

  };
  
}

#ifndef KPENGINE_RUNTIME_HANDLE_H
#define KPENGINE_RUNTIME_HANDLE_H

#include <cstdint>
#include <vector>
#include <functional>
#define KPENGINE_NULL_HANDLE UINT32_MAX
namespace kpengine{

    /**
     *  define a empty struct like struct Texture{}; 
     *  now, Texture is a Tag, using TextureHandle = Handle<Tag>
     **/
     
    template<typename Tag>
    struct Handle{  
        uint32_t id;
        uint16_t generation ;
    
        Handle():id(KPENGINE_NULL_HANDLE), generation(0){}
        Handle(uint32_t in_id, uint16_t in_generation):id(in_id), generation(in_generation){}


        bool IsValid() const{return id != KPENGINE_NULL_HANDLE;}

        bool operator==(const Handle& rhs) const
        {
            return id == rhs.id && generation == rhs.generation;
        }
    };


    /**
     * T is the struct or type of resource you want to use handle system to manager
     * Like struct TextureSource can be pass as T
    **/
    template<typename HandleT>
    class HandleSystem{ 
    public:
        HandleSystem(): generations_({}), free_slots_({}){}
        HandleT Create()
        {
            uint32_t id = KPENGINE_NULL_HANDLE;
            if(!free_slots_.empty())
            {
                id = free_slots_.back();
                free_slots_.pop_back();
            }
            else
            {
                id = static_cast<uint32_t>(generations_.size());
                generations_.push_back(0);
            }

            return {id, generations_[id]};
        }

        uint32_t Get(const HandleT& handle) const
        {
            if(IsHandleValid(handle))
            {
                return handle.id;
            }
            return KPENGINE_NULL_HANDLE;
        }

        bool Destroy(const HandleT& handle)
        {
            if(IsHandleValid(handle))
            {
                free_slots_.push_back(handle.id);
                ++generations_[handle.id];
                return true;
            }
            return false;
        }

        bool IsHandleValid(const HandleT& handle) const
        {
            return handle.IsValid() && handle.id < generations_.size() &&
                   handle.generation == generations_[handle.id];
        }

    private:
        std::vector<uint16_t> generations_;
        std::vector<uint32_t> free_slots_;
    };

}

template<typename Tag>
struct std::hash<kpengine::Handle<Tag>> {
    size_t operator()(const kpengine::Handle<Tag>& h) const noexcept {
        // combine id and generation
        if constexpr (sizeof(size_t) < 8)
            return size_t(h.id) * 2654435761u ^ h.generation;
        return static_cast<size_t>((uint64_t(h.id) << 32) ^ h.generation);
    }
};


#endif

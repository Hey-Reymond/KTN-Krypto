#include "backends/BackendFactory.hpp"

#if defined(KTN_HAS_ADL)
#include "backends/adl/AdlBackend.hpp"
#endif

namespace ktn {

BackendSelection selectBackend() {
    BackendSelection result;

    // TODO(M7): AdlxBackend para RDNA, antes do ADL.

#if defined(KTN_HAS_ADL)
    {
        auto adl = std::make_unique<AdlBackend>();
        std::string error;
        if (adl->initialize(error)) {
            result.backend = std::move(adl);
            return result;
        }
        result.attempts.push_back("ADL: " + error);
    }
#else
    result.attempts.push_back("ADL: disponível apenas no Windows");
#endif

    return result;
}

}  // namespace ktn

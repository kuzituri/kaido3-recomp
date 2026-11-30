#include "module_factories.h"

#include <array>
#include <cstdint>

namespace ps2x::iop::detail
{
    namespace
    {
        constexpr uint32_t kCdvdstmSid = 0x80000597u;

        class CdvdstmService final : public IopService
        {
        public:
            explicit CdvdstmService(IopHost &host)
                : m_host(host)
            {
            }

            [[nodiscard]] std::string_view name() const override
            {
                return "cdvdstm";
            }

            [[nodiscard]] std::span<const uint32_t> sids() const override
            {
                return kSids;
            }

            [[nodiscard]] std::span<const std::string_view> moduleAliases() const override
            {
                return kModuleAliases;
            }

            void reset() override
            {
            }

            [[nodiscard]] RpcResult handleRpc(const RpcRequest &request) override
            {
                if (request.sid != kCdvdstmSid)
                {
                    return {};
                }

                // CDVDSTM (CDVD Stream) provides streaming CD reads for MPEG
                // playback. As an HLE stub, acknowledge all RPCs with success
                // so the EE side can proceed with CD stream setup and MPEG
                // decoding without waiting indefinitely for an IOP response.
                RpcResult result;
                result.handled = true;
                result.resultAddress = request.receive.address;
                result.signalCompletion = true;
                result.signalNowaitCompletion = true;
                return result;
            }

        private:
            inline static constexpr std::array<uint32_t, 1> kSids{kCdvdstmSid};
            inline static constexpr std::array<std::string_view, 1> kModuleAliases{"cdvdstm"};

            IopHost &m_host;
        };
    }

    std::unique_ptr<IopService> createCdvdstmService(IopHost &host)
    {
        return std::make_unique<CdvdstmService>(host);
    }
}

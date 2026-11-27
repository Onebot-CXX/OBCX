#include "satori/bot/recipe.hpp"
#include "core/bot/configuration_fingerprint.hpp"
#include "core/bot/platform_catalog.hpp"
#include "satori/bot/command_adapter.hpp"
#include "satori/bot/event_ingress.hpp"
#include "satori/bot/operation_component.hpp"
#include "satori/bot/operation_definitions.hpp"
#include "satori/bot/platform_adapter.hpp"
#include "satori/bot/protocol.hpp"
#include "satori/bot/transport.hpp"

namespace obcx::satori::bot {
namespace {
auto recipe() -> core::BotRecipeDescription {
  return {
      .recipe_id = "satori.v1.satori",
      .surface = surface,
      .transport = "satori",
      .components =
          {
              {core::ComponentId{capability_ids::protocol},
               {core::CapabilityId{capability_ids::protocol}},
               {}},
              {core::ComponentId{capability_ids::transport},
               {core::CapabilityId{capability_ids::transport}},
               {core::CapabilityId{capability_ids::protocol}}},
              {core::ComponentId{capability_ids::event_ingress_component},
               {core::CapabilityId{
                   std::string{core::bot_capability_ids::events}}},
               capability_ids::protocol_and_transport()},
              {core::ComponentId{capability_ids::operations_component},
               {core::CapabilityId{
                   std::string{core::bot_capability_ids::operations}}},
               capability_ids::protocol_and_transport()},
          },
      .advertised_actions = operation_actions(),
  };
}
} // namespace

void register_recipes(core::BotPlatformCatalog &catalog) {
  catalog.register_recipe(
      {surface, "satori", "satori",
       [](const core::BotInstallationInput &input,
          const toml::table &connection, std::string_view path) {
         const auto typed = configuration::parse_connection(connection, path);
         return std::make_shared<core::BotInstallationPlan>(
             [typed,
              installation = model::BotInstallationRef{model::Platform::Satori,
                                                       input.installation_id}](
                 boost::asio::io_context &executor,
                 std::shared_ptr<core::BoundedFileReader> reader) {
               const bool local_files = static_cast<bool>(reader);
               std::vector<std::unique_ptr<core::BotComponent>> components;
               components.push_back(
                   std::make_unique<SatoriProtocolComponent>());
               components.push_back(std::make_unique<SatoriTransportComponent>(
                   executor, typed, installation, std::move(reader)));
               components.push_back(
                   std::make_unique<SatoriEventIngressComponent>(
                       executor.get_executor(), installation.installation_id,
                       typed.self_id));
               components.push_back(std::make_unique<SatoriOperationsComponent>(
                   installation, local_files));
               return components;
             },
             common::BotInstallationMetadata{input.installation_id,
                                             input.enabled,
                                             input.surface,
                                             input.transport,
                                             "satori",
                                             {}},
             recipe(), core::configuration_digest(connection),
             make_command_adapter());
       },
       platform_adapter()});
}
} // namespace obcx::satori::bot

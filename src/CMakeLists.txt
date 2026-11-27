set(OBCX_GENERIC_RUNTIME_SOURCES
    common/logger.cpp
    common/cli_handler.cpp
    common/control_fifo.cpp
    tui/tui_app.cpp
    tui/tui_layout.cpp
    tui/tui_selection.cpp
    common/json_utils.cpp
    common/message_type.cpp
    common/config_snapshot.cpp
    common/secret_store.cpp
    core/runtime/process_configuration.cpp
    network/curl_asio_multi.cpp
    network/http_client.cpp
    network/image_fetch.cpp
    network/websocket_client.cpp
    network/websocket_write_queue.cpp
    network/proxy_http_client.cpp
    core/actor/actor_manager.cpp
    core/actor/actor_generation_lifecycle.cpp
    core/actor/blocking_executor.cpp
    core/actor/command_availability.cpp
    core/actor/actor_package_stager.cpp
    core/actor/actor_work_stealing_executor.cpp
    core/actor/native_actor_scheduler.cpp
    core/bot/bot_component_runtime.cpp
    core/bot/bot_event_components.cpp
    core/bot/bot_installation_assembler.cpp
    core/bot/bot_installation_directory.cpp
    core/bot/bounded_file_reader.cpp
    core/bot/bot_operation_dispatcher.cpp
    core/bot/operation_registry.cpp
    core/bot/reply_evidence_store.cpp
    core/bot/self_identity_cache.cpp
    core/bot/platform_catalog.cpp
    core/bot/installation_plan.cpp
    core/command/command_coordinator.cpp
    core/command/command_source.cpp
    core/command/command_scope.cpp
    core/runtime/command_scope_resolver.cpp
    core/command/command_availability_builder.cpp
    core/command/command_matcher.cpp
    core/infrastructure/db_manager.cpp
    core/infrastructure/process_staging_uuid.cpp
    core/runtime/actor_runtime_reload_controller.cpp
    core/runtime/message_event_ingress.cpp
    core/runtime/orchestrator.cpp
    core/runtime/conversation_resolver.cpp
    core/runtime/runtime_generation.cpp
    core/runtime/runtime_thread_budget.cpp
)
add_library(obcx_generic_runtime_objects OBJECT ${OBCX_GENERIC_RUNTIME_SOURCES})

set(OBCX_ONEBOT11_RUNTIME_SOURCES
    onebot11/network/http/connection_manager.cpp
    onebot11/network/websocket/action_request_tracker.cpp
    onebot11/network/websocket/connection_manager.cpp
    onebot11/network/websocket/standard_ws_wire.cpp
    onebot11/adapter/protocol_adapter.cpp
    onebot11/adapter/message_converter.cpp
    onebot11/adapter/event_converter.cpp
    onebot11/bot/operations.cpp
    onebot11/bot/platform_adapter.cpp
    onebot11/bot/received_media.cpp
    onebot11/bot/qq_face_catalog.cpp
    onebot11/bot/special_content.cpp
    onebot11/bot/content_observations.cpp
    onebot11/bot/user_target.cpp
    onebot11/bot/forward_preflight.cpp
    onebot11/bot/standard_common.cpp
    onebot11/bot/standard_execution.cpp
    onebot11/bot/standard_wire_codec.cpp
    onebot11/bot/standard_call_state.cpp
    onebot11/bot/standard_operations.cpp
    onebot11/bot/standard_client.cpp
    onebot11/bot/standard_operation_binding.cpp
    onebot11/bot/standard_queries.cpp
    onebot11/bot/standard_media_queries.cpp
    onebot11/bot/standard_mutations.cpp
    onebot11/bot/standard_sensitive.cpp
    onebot11/bot/standard_service.cpp
    onebot11/bot/standard_content.cpp
    onebot11/bot/standard_composition.cpp
    onebot11/bot/standard_events.cpp
    onebot11/bot/standard_send.cpp
    onebot11/bot/standard_lookup.cpp
    onebot11/bot/standard_login.cpp
    onebot11/bot/standard_login_coordinator.cpp
    onebot11/bot/standard_event_actions.cpp
    onebot11/bot/standard_event_runtime.cpp
    onebot11/bot/standard_actor_events.cpp
    onebot11/bot/response_parser.cpp
    onebot11/bot/configuration.cpp
    onebot11/bot/recipe.cpp
    onebot11/bot/protocol.cpp
    onebot11/bot/transport.cpp
    onebot11/bot/event_ingress.cpp
    onebot11/bot/command_adapter.cpp
)
set_source_files_properties(onebot11/bot/qq_face_catalog.cpp
                            PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
add_library(obcx_onebot11_runtime_objects OBJECT ${OBCX_ONEBOT11_RUNTIME_SOURCES})

set(OBCX_TELEGRAM_RUNTIME_SOURCES
    telegram/adapter/protocol_adapter.cpp
    telegram/network/http/connection_manager.cpp
    telegram/bot/operations.cpp
    telegram/bot/platform_adapter.cpp
    telegram/bot/bot_send.cpp
    telegram/bot/sticker_send.cpp
    telegram/bot/response_parser.cpp
    telegram/bot/configuration.cpp
    telegram/bot/recipe.cpp
    telegram/bot/protocol.cpp
    telegram/bot/transport.cpp
    telegram/bot/event_ingress.cpp
    telegram/bot/command_adapter.cpp
    telegram/bot/command_catalog_component.cpp
)
add_library(obcx_telegram_runtime_objects OBJECT ${OBCX_TELEGRAM_RUNTIME_SOURCES})

set(OBCX_SATORI_RUNTIME_SOURCES
    satori/adapter/element_codec.cpp
    satori/adapter/protocol_adapter.cpp
    satori/bot/command_adapter.cpp
    satori/bot/configuration.cpp
    satori/bot/event_ingress.cpp
    satori/bot/operations.cpp
    satori/bot/platform_adapter.cpp
    satori/bot/protocol.cpp
    satori/bot/received_media.cpp
    satori/bot/recipe.cpp
    satori/bot/transport.cpp
    satori/network/connection_manager.cpp
)
add_library(obcx_satori_runtime_objects OBJECT ${OBCX_SATORI_RUNTIME_SOURCES})

# The generic archive is independently linkable without platform modules.
add_library(obcx_generic_runtime STATIC $<TARGET_OBJECTS:obcx_generic_runtime_objects>)
add_library(obcx_core SHARED
  $<TARGET_OBJECTS:obcx_generic_runtime_objects>
  $<TARGET_OBJECTS:obcx_onebot11_runtime_objects>
  $<TARGET_OBJECTS:obcx_telegram_runtime_objects>
  $<TARGET_OBJECTS:obcx_satori_runtime_objects>)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

target_include_directories(obcx_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/obcx>)

target_link_libraries(
        obcx_core
        PUBLIC fmt::fmt
        spdlog::spdlog
        ${BOOST_SYSTEM_TARGET}
        ZLIB::ZLIB
        ${BROTLIDEC_TARGET}
        ${ZSTD_TARGET}
        nlohmann_json::nlohmann_json
        Threads::Threads
        OpenSSL::SSL
        OpenSSL::Crypto
        ${OBCX_SQLITE_TARGET}
        obcx::tomlplusplus
        ftxui::screen
        ftxui::dom
        ftxui::component
        re2::re2)

# Identical toolchain/network definitions across object boundaries. These
# implementation targets are process-private and are not exported in the SDK.
foreach(_runtime IN ITEMS obcx_generic_runtime_objects obcx_onebot11_runtime_objects
                          obcx_telegram_runtime_objects obcx_satori_runtime_objects
                          obcx_generic_runtime)
  target_include_directories(${_runtime} PUBLIC
    ${CMAKE_SOURCE_DIR}/include ${CMAKE_BINARY_DIR}/generated)
  target_link_libraries(${_runtime} PUBLIC fmt::fmt
        spdlog::spdlog
        ${BOOST_SYSTEM_TARGET}
        ZLIB::ZLIB
        ${BROTLIDEC_TARGET}
        ${ZSTD_TARGET}
        nlohmann_json::nlohmann_json
        Threads::Threads
        OpenSSL::SSL
        OpenSSL::Crypto
        ${OBCX_SQLITE_TARGET}
        obcx::tomlplusplus
        ftxui::screen
        ftxui::dom
        ftxui::component
        re2::re2)
  target_compile_features(${_runtime} PUBLIC cxx_std_26)
  target_compile_options(${_runtime} PUBLIC -freflection)
  if(OBCX_ENABLE_JEMALLOC_PROFILING)
    target_compile_options(${_runtime} PRIVATE -fno-omit-frame-pointer)
  endif()
  set_target_properties(${_runtime} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  if(OBCX_ENABLE_IO_URING AND OBCX_IO_URING_TARGET)
    target_compile_definitions(${_runtime} PUBLIC BOOST_ASIO_HAS_IO_URING=1)
    target_link_libraries(${_runtime} PUBLIC ${OBCX_IO_URING_TARGET})
  endif()
endforeach()

target_link_libraries(obcx_core PRIVATE CURL::libcurl)
target_link_libraries(obcx_generic_runtime_objects PRIVATE CURL::libcurl)
target_link_libraries(obcx_generic_runtime PRIVATE CURL::libcurl)
target_link_libraries(obcx_onebot11_runtime_objects PRIVATE obcx_generic_runtime)
target_link_libraries(obcx_telegram_runtime_objects PRIVATE obcx_generic_runtime)
target_link_libraries(obcx_satori_runtime_objects PRIVATE obcx_generic_runtime)

target_compile_features(obcx_core PUBLIC cxx_std_26)
target_compile_options(obcx_core PUBLIC -freflection)
foreach(_runtime IN ITEMS obcx_core obcx_generic_runtime_objects
                          obcx_onebot11_runtime_objects obcx_telegram_runtime_objects
                          obcx_satori_runtime_objects obcx_generic_runtime)
  if(APPLE)
    target_compile_definitions(${_runtime} PRIVATE
      OBCX_INSTALL_NAME_TOOL_EXECUTABLE="${OBCX_INSTALL_NAME_TOOL_EXECUTABLE}"
      OBCX_OTOOL_EXECUTABLE="${OBCX_OTOOL_EXECUTABLE}"
      OBCX_CODESIGN_EXECUTABLE="${OBCX_CODESIGN_EXECUTABLE}")
  else()
    target_compile_definitions(${_runtime} PRIVATE
      OBCX_PATCHELF_EXECUTABLE="${OBCX_PATCHELF_EXECUTABLE}")
  endif()
endforeach()
if(APPLE)
  target_link_options(obcx_core PRIVATE "LINKER:-headerpad_max_install_names")
endif()

# ============================================================================
# Boost.Asio io_uring backend
# ----------------------------------------------------------------------------
# When OBCX_ENABLE_IO_URING is ON and liburing was found (see top-level
# CMakeLists.txt), expose Boost.Asio's io_uring support and link liburing.
# Keep epoll enabled so socket/timer I/O does not depend on io_uring queue
# creation succeeding at runtime. These macros are PUBLIC because Asio is
# header-only and every translation unit that includes <boost/asio.hpp> must
# see the same config.
# ============================================================================
if(OBCX_ENABLE_IO_URING AND OBCX_IO_URING_TARGET)
  target_compile_definitions(obcx_core PUBLIC BOOST_ASIO_HAS_IO_URING=1)
  target_link_libraries(obcx_core PUBLIC ${OBCX_IO_URING_TARGET})
endif()

# Enable position independent code for shared library compatibility
set_target_properties(
  obcx_core PROPERTIES POSITION_INDEPENDENT_CODE ON
                       OBCX_SDK_VERSION "${PROJECT_VERSION}"
                       OBCX_ACTOR_ABI_GENERATION 4
                       EXPORT_PROPERTIES "OBCX_SDK_VERSION;OBCX_ACTOR_ABI_GENERATION"
                       INSTALL_RPATH_USE_LINK_PATH TRUE)

# Alias target for consistent usage (in-tree and installed)
add_library(obcx::obcx_core ALIAS obcx_core)

# Include the generated version header
target_include_directories(obcx_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>)

# Bot API entry points belong to the complete SDK, including its matching core.
# Consumers receive the core dependency transitively; no standalone platform
# implementation libraries or runtime platform plugins are introduced.
add_library(bot_common_sdk INTERFACE)
add_library(obcx::bot_common_sdk ALIAS bot_common_sdk)
target_include_directories(bot_common_sdk INTERFACE
  $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/obcx>)
target_compile_features(bot_common_sdk INTERFACE cxx_std_26)
target_compile_options(bot_common_sdk INTERFACE -freflection)
target_link_libraries(bot_common_sdk INTERFACE
  obcx_core nlohmann_json::nlohmann_json ${BOOST_SYSTEM_TARGET} Threads::Threads)
foreach(_platform IN ITEMS onebot11 telegram satori)
  add_library(bot_${_platform}_sdk INTERFACE)
  add_library(obcx::bot_${_platform}_sdk ALIAS bot_${_platform}_sdk)
  target_link_libraries(bot_${_platform}_sdk INTERFACE bot_common_sdk)
endforeach()

# ===== Install rules =====

# Install the library target
install(TARGETS obcx_core bot_common_sdk bot_onebot11_sdk bot_telegram_sdk
    bot_satori_sdk
    EXPORT obcx-sdk-targets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx)

# Install the actor-package SDK surface. Runtime application, protocol, and
# transport implementation headers are intentionally not exported.
install(FILES
    ${CMAKE_SOURCE_DIR}/include/common/config_snapshot.hpp
    ${CMAKE_SOURCE_DIR}/include/common/bot_installation_metadata.hpp
    ${CMAKE_SOURCE_DIR}/include/common/failure_streak.hpp
    ${CMAKE_SOURCE_DIR}/include/common/json_utils.hpp
    ${CMAKE_SOURCE_DIR}/include/common/logger.hpp
    ${CMAKE_SOURCE_DIR}/include/common/message_type.hpp
    ${CMAKE_SOURCE_DIR}/include/common/secret_store.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/common)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_asio.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_generation_lifecycle.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_event_publisher.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_restart_constraints.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_commands.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/command_availability.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/command_source.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/command_scope.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_manager.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_messages.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_task.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/actor_work_stealing_executor.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/blocking_executor.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/native_actor_scheduler.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/reflected_actor.hpp
    ${CMAKE_SOURCE_DIR}/include/core/actor/reflected_actor_impl.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/core/actor)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/core/bot/ids.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_ids.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_codec.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_media.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_messaging.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_events.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/received_observations.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_queries.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/send_gateway_codec.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/bot_client.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/conversation_resolver.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/json_codec.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/validation.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/references.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/operation_error.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/operation_result.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/operation_traits.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/gateway_codec.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/operation_gateway.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/structured_operation_gateway.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/owned_structured_operation_gateway.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/self_info.hpp
    ${CMAKE_SOURCE_DIR}/include/core/bot/typed_operation.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/core/bot)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/actions.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/types.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/user_target.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/message_lookup.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/operations.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/client.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/group_forward.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/forward_observation.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/forward_preflight.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/forward_outcome.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/media_path.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/special_content.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/presentation_observation.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_common.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_execution.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_operations.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_client.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_queries.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_media_queries.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_mutations.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_sensitive.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_service.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_content.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_composition.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_events.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_send.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_lookup.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_login.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_event_actions.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_event_runtime.hpp
    ${CMAKE_SOURCE_DIR}/include/onebot11/bot/standard_actor_events.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/onebot11/bot)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/telegram/bot/actions.hpp
    ${CMAKE_SOURCE_DIR}/include/telegram/bot/client.hpp
    ${CMAKE_SOURCE_DIR}/include/telegram/bot/bot_operations.hpp
    ${CMAKE_SOURCE_DIR}/include/telegram/bot/bot_views.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/telegram/bot)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/satori/bot/actions.hpp
    ${CMAKE_SOURCE_DIR}/include/satori/bot/types.hpp
    ${CMAKE_SOURCE_DIR}/include/satori/bot/operations.hpp
    ${CMAKE_SOURCE_DIR}/include/satori/bot/client.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/satori/bot)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/core/infrastructure/db_manager.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/core/infrastructure)

install(FILES
    ${CMAKE_SOURCE_DIR}/include/network/http_client.hpp
    ${CMAKE_SOURCE_DIR}/include/network/image_fetch.hpp
    ${CMAKE_SOURCE_DIR}/include/network/proxy_http_client.hpp
    ${CMAKE_SOURCE_DIR}/include/network/connection_config.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/network)

# Install the generated version.hpp
install(FILES ${CMAKE_BINARY_DIR}/generated/obcx/version.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/obcx/obcx)

# Export targets with namespace
install(EXPORT obcx-sdk-targets
    FILE obcx-sdk-targets.cmake
    NAMESPACE obcx::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/obcx-sdk)

# Generate and install package config files
configure_package_config_file(
    ${CMAKE_SOURCE_DIR}/cmake/obcx-sdk-config.cmake.in
    ${CMAKE_BINARY_DIR}/obcx-sdk-config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/obcx-sdk)

write_basic_package_version_file(
    ${CMAKE_BINARY_DIR}/obcx-sdk-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

install(FILES
    ${CMAKE_BINARY_DIR}/obcx-sdk-config.cmake
    ${CMAKE_BINARY_DIR}/obcx-sdk-config-version.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/obcx-sdk)

# Install build helper modules alongside the SDK
install(FILES
    ${CMAKE_SOURCE_DIR}/cmake/OBCXPackages.cmake
    ${CMAKE_SOURCE_DIR}/cmake/OBCXToml.cmake
    ${CMAKE_SOURCE_DIR}/cmake/OBCXActorIdentity.cmake
    ${CMAKE_SOURCE_DIR}/cmake/OBCXPackageProviders.cmake
    ${CMAKE_SOURCE_DIR}/cmake/package_cmake.py
    ${CMAKE_SOURCE_DIR}/cmake/package_tool.py
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/obcx-sdk)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/cmake/obcx_package
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/obcx-sdk
    FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE)
install(FILES
    ${CMAKE_SOURCE_DIR}/schemas/package.schema.json
    ${CMAKE_SOURCE_DIR}/schemas/workspace.schema.json
    ${CMAKE_SOURCE_DIR}/schemas/resolved-packages.schema.json
    ${CMAKE_SOURCE_DIR}/schemas/package-build-receipt.schema.json
    DESTINATION ${CMAKE_INSTALL_DATADIR}/obcx/schemas)

add_subdirectory(app)

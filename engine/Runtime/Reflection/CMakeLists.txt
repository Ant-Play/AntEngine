add_library(AntReflection STATIC
  Public/FrozenPropertyIdentity.h
  Public/FunctionCall.h
  Public/FunctionInfo.h
  Public/PropertyFlags.h
  Public/PropertyInfo.h
  Public/PreparedPropertyWrite.h
  Public/PreparedSceneObjectReferenceAccess.h
  Public/PropertyPath.h
  Public/PropertyValue.h
  Public/SchemaFingerprint.h
  Public/TypeId.h
  Public/TypeInfo.h
  Public/TypeRegistry.h
  Private/FunctionInfo.cpp
  Private/PropertyPath.cpp
  Private/PreparedPropertyWrite.cpp
  Private/PreparedSceneObjectReferenceAccess.cpp
  Private/TestSupport/PreparedPropertyWriteTestAccess.h
  Private/TestSupport/PreparedSceneObjectReferenceAccessTestAccess.h
  Private/PropertyValue.cpp
  Private/TypeInfo.cpp
  Private/TypeRegistry.cpp
)

add_library(Ant::Reflection ALIAS AntReflection)

target_include_directories(AntReflection
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntReflection PUBLIC
  Ant::Core
)

ant_configure_target(AntReflection)

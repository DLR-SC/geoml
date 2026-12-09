# geoml-gui: an interactive Qt application to experiment with the geoml API

find_package(Qt5 5.12 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenGL REQUIRED)

set(CMAKE_AUTOMOC ON)

set(GEOML_GUI_SOURCES
    main.cpp

    model/Value.h
    model/Value.cpp
    model/ModelObject.h
    model/ModelObject.cpp
    model/Operation.h
    model/Operation.cpp
    model/Document.h
    model/Document.cpp

    operations/Operations.h
    operations/CurveOperations.cpp
    operations/SurfaceOperations.cpp
    operations/BlendOperations.cpp
    operations/ShapeOperations.cpp
    operations/TransformOperations.cpp
    operations/NamingOperations.cpp
    operations/UtilityOperations.cpp
    operations/ParamOperations.cpp
    operations/SdfOperations.cpp

    sdf/Sdf.h
    sdf/Sdf.cpp
    sdf/SdfGrid.h
    sdf/SdfGrid.cpp
    sdf/SdfBrep.h
    sdf/SdfBrep.cpp

    render/RenderScene.h
    render/RenderEngine.h
    render/RenderEngine.cpp

    view/OccViewer.h
    view/OccViewer.cpp
    view/ObjectListModel.h
    view/ObjectListModel.cpp
    view/OperationBrowser.h
    view/OperationBrowser.cpp
    view/ParameterEditor.h
    view/ParameterEditor.cpp
    view/PropertiesView.h
    view/PropertiesView.cpp
    view/NodeEditor.h
    view/NodeEditor.cpp
    view/RenderView.h
    view/RenderView.cpp
    view/MainWindow.h
    view/MainWindow.cpp

    controller/ViewerController.h
    controller/ViewerController.cpp
    controller/AppController.h
    controller/AppController.cpp
    controller/RenderController.h
    controller/RenderController.cpp
    controller/Examples.h
    controller/Examples.cpp
)

add_executable(geoml-gui WIN32 ${GEOML_GUI_SOURCES})
target_include_directories(geoml-gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(geoml-gui PRIVATE cxx_std_17)

# the GUI links the geoml library directly and uses OCC's 3D visualization toolkits
target_link_libraries(geoml-gui PRIVATE
    geoml
    Qt5::Widgets
    OpenGL::GL
    TKV3d TKService TKOpenGl TKMesh TKHLR
)

if(MSVC)
    target_compile_options(geoml-gui PRIVATE /bigobj)
    target_compile_definitions(geoml-gui PRIVATE _USE_MATH_DEFINES NOMINMAX _SILENCE_CXX17_ITERATOR_BASE_CLASS_DEPRECATION_WARNING)
endif()

install(TARGETS geoml-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# let the build tree executable find the Qt platform plugins without setting QT_PLUGIN_PATH
get_target_property(_geoml_qmake Qt5::qmake IMPORTED_LOCATION)
if(_geoml_qmake)
    execute_process(COMMAND "${_geoml_qmake}" -query QT_INSTALL_PLUGINS
                    OUTPUT_VARIABLE _geoml_qt_plugins OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_geoml_qt_plugins)
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/qt.conf" "[Paths]\nPlugins = ${_geoml_qt_plugins}\n")
    endif()
endif()

#include "core/text/localization.h"

#include <windows.h>

#include <atomic>
#include <unordered_map>

namespace uf::core {
namespace {

std::atomic<Language> g_language{ Language::English };

const std::unordered_map<std::wstring_view, const wchar_t*> kSpanish{
    // Product and window chrome.
    { L"Search", L"Buscar" },
    { L"Unforgettable Search", L"Unforgettable Search" },
    { L"Minimize", L"Minimizar" },
    { L"Maximize", L"Maximizar" },
    { L"Restore", L"Restaurar" },
    { L"Close", L"Cerrar" },
    { L"Hide window", L"Ocultar ventana" },
    { L"Show window", L"Mostrar ventana" },
    { L"Menu", L"Menú" },
    { L"Settings", L"Ajustes" },
    { L"Exit", L"Salir" },

    // Search field and filters.
    { L"Search files, folders and apps", L"Buscar archivos, carpetas y aplicaciones" },
    { L"Search by name, extension or path", L"Busca por nombre, extensión o ruta" },
    { L"All", L"Todo" },
    { L"Files", L"Archivos" },
    { L"Folders", L"Carpetas" },
    { L"Apps", L"Aplicaciones" },
    { L"Filter", L"Filtro" },
    { L"Search field", L"Campo de búsqueda" },
    { L"Search results", L"Resultados de búsqueda" },
    { L"Results", L"Resultados" },
    { L"Result list", L"Lista de resultados" },
    { L"Details", L"Detalles" },
    { L"Status", L"Estado" },
    { L"Recent", L"Recientes" },
    { L"Start Menu apps", L"Aplicaciones del menú Inicio" },
    { L"Name", L"Nombre" },
    { L"Location", L"Ubicación" },
    { L"Kind", L"Tipo" },
    { L"Size", L"Tamaño" },
    { L"Modified", L"Modificado" },
    { L"Path", L"Ruta" },
    { L"Type", L"Tipo" },
    { L"File", L"Archivo" },
    { L"Folder", L"Carpeta" },
    { L"App", L"Aplicación" },
    { L"Shortcut", L"Acceso directo" },
    { L"Target", L"Destino" },
    { L"Drive", L"Unidad" },

    // Empty, loading and error states.
    { L"Type to search your files", L"Escribe para buscar en tus archivos" },
    { L"Unforgettable Search indexes the names of your files, folders and Start Menu apps locally. Nothing leaves this PC.",
      L"Unforgettable Search indexa los nombres de tus archivos, carpetas y aplicaciones del menú Inicio de forma local. Nada sale de este equipo." },
    { L"No results", L"Sin resultados" },
    { L"Nothing matches this search.", L"Nada coincide con esta búsqueda." },
    { L"Try a shorter word, an extension like .png, or a path like path:Documents.",
      L"Prueba una palabra más corta, una extensión como .png o una ruta como path:Documents." },
    { L"Indexing…", L"Indexando…" },
    { L"Reading the MFT…", L"Leyendo la MFT…" },
    { L"Reading folders…", L"Leyendo carpetas…" },
    { L"Loading the saved index…", L"Cargando el índice guardado…" },
    { L"Refreshing the index…", L"Actualizando el índice…" },
    { L"Administrator access required", L"Se requiere acceso de administrador" },
    { L"The MFT index needs administrator rights. The folder index works without them.",
      L"El índice MFT necesita permisos de administrador. El índice de carpetas funciona sin ellos." },
    { L"Restart elevated", L"Reiniciar como administrador" },
    { L"Running as administrator", L"Ejecutándose como administrador" },
    { L"The app could not restart as administrator.",
      L"La aplicación no pudo reiniciarse como administrador." },
    { L"Windows could not update the sign-in setting.",
      L"Windows no pudo actualizar la opción de inicio de sesión." },
    { L"Use the folder index", L"Usar el índice de carpetas" },
    { L"The index could not be built.", L"No se pudo crear el índice." },
    { L"No NTFS volumes were found.", L"No se encontraron volúmenes NTFS." },
    { L"The USN record version is not supported.",
      L"La versión de registro del USN no es compatible." },
    { L"No folders could be read.", L"No se pudo leer ninguna carpeta." },
    { L"Indexing is unavailable.", L"La indexación no está disponible." },
    { L"Unforgettable Search could not start.", L"No se pudo iniciar Unforgettable Search." },
    { L"Direct2D could not be initialized.", L"No se pudo inicializar Direct2D." },
    { L"DirectWrite could not be initialized.", L"No se pudo inicializar DirectWrite." },
    { L"Windows Imaging Component could not be initialized.",
      L"No se pudo inicializar Windows Imaging Component." },
    { L"The typography system could not be initialized.",
      L"No se pudo inicializar el sistema tipográfico." },
    { L"The Direct2D render target could not be created.",
      L"No se pudo crear el destino de dibujo de Direct2D." },
    { L"The brand image could not be decoded.", L"No se pudo decodificar la imagen de marca." },
    { L"No font collection could be loaded.", L"No se pudo cargar ninguna colección de fuentes." },
    { L"The Windows font collection is unavailable.",
      L"La colección de fuentes de Windows no está disponible." },
    { L"The window class could not be registered ({}).",
      L"No se pudo registrar la clase de ventana ({})." },
    { L"The main window could not be created ({}).",
      L"No se pudo crear la ventana principal ({})." },

    // Status and counts.
    { L"Ready", L"Listo" },
    { L"{} items", L"{} elementos" },
    { L"1 item", L"1 elemento" },
    { L"{} files", L"{} archivos" },
    { L"1 file", L"1 archivo" },
    { L"{} folders", L"{} carpetas" },
    { L"1 folder", L"1 carpeta" },
    { L"{} apps", L"{} aplicaciones" },
    { L"1 app", L"1 aplicación" },
    { L"{} matches", L"{} coincidencias" },
    { L"1 match", L"1 coincidencia" },
    { L"{} ms", L"{} ms" },
    { L"{} of {} items", L"{} de {} elementos" },
    { L"Showing the first {} results", L"Mostrando los primeros {} resultados" },
    { L"{} indexed", L"{} indexado" },
    { L"Folder index", L"Índice de carpetas" },
    { L"MFT index", L"Índice MFT" },
    { L"Index updated", L"Índice actualizado" },
    { L"Index rebuilt", L"Índice reconstruido" },
    { L"The index is up to date.", L"El índice está actualizado." },
    { L"Indexing in the background", L"Indexando en segundo plano" },
    { L"The first index takes a few seconds.", L"El primer índice tarda unos segundos." },
    { L"{} volumes", L"{} volúmenes" },
    { L"1 volume", L"1 volumen" },
    { L"Updates live through the USN journal", L"Se actualiza en vivo mediante el diario USN" },
    { L"Refresh to see new files", L"Actualiza para ver archivos nuevos" },

    // Actions.
    { L"Open", L"Abrir" },
    { L"Open file", L"Abrir archivo" },
    { L"Open folder", L"Abrir carpeta" },
    { L"Run app", L"Ejecutar aplicación" },
    { L"Reveal in Explorer", L"Mostrar en el Explorador" },
    { L"Copy path", L"Copiar ruta" },
    { L"Copy name", L"Copiar nombre" },
    { L"Properties", L"Propiedades" },
    { L"Run as administrator", L"Ejecutar como administrador" },
    { L"Reindex", L"Reindexar" },
    { L"Refresh", L"Actualizar" },
    { L"Light theme", L"Tema claro" },
    { L"Dark theme", L"Tema oscuro" },
    { L"Follow system", L"Seguir el sistema" },
    { L"Automatic", L"Automático" },
    { L"Show hidden items", L"Mostrar elementos ocultos" },
    { L"Always on top", L"Siempre visible" },
    { L"Hide when focus is lost", L"Ocultar al perder el foco" },
    { L"Open at sign-in", L"Abrir al iniciar sesión" },
    { L"Search syntax", L"Sintaxis de búsqueda" },
    { L"Keyboard shortcuts", L"Atajos de teclado" },
    { L"About", L"Acerca de" },
    { L"Selected", L"Seleccionado" },
    { L"Copied", L"Copiado" },
    { L"The path was copied.", L"Se copió la ruta." },
    { L"The name was copied.", L"Se copió el nombre." },
    { L"This item is no longer available", L"Este elemento ya no está disponible" },
    { L"The file no longer exists.", L"El archivo ya no existe." },
    { L"Windows could not open this item.", L"Windows no pudo abrir este elemento." },
    { L"Windows could not show this item in Explorer.",
      L"Windows no pudo mostrar este elemento en el Explorador." },
    { L"Windows could not show the properties.", L"Windows no pudo mostrar las propiedades." },
    { L"The item could not be found", L"No se pudo encontrar el elemento" },
    { L"The folder could not be found", L"No se pudo encontrar la carpeta" },
    { L"Access was denied", L"Se denegó el acceso" },
    { L"The folder handle is not valid", L"El identificador de carpeta no es válido" },
    { L"There is not enough memory", L"No hay suficiente memoria" },
    { L"The drive is not available", L"La unidad no está disponible" },
    { L"The drive is not ready", L"La unidad no está lista" },
    { L"The item is in use by another program", L"Otro programa está usando el elemento" },
    { L"The file already exists", L"El archivo ya existe" },
    { L"The path contains invalid characters", L"La ruta contiene caracteres no válidos" },
    { L"The path is not a folder", L"La ruta no es una carpeta" },
    { L"The path is too long", L"La ruta es demasiado larga" },
    { L"There is not enough space on the disk", L"No hay suficiente espacio en el disco" },
    { L"The disk is write-protected", L"El disco está protegido contra escritura" },
    { L"The network path could not be found", L"No se pudo encontrar la ruta de red" },
    { L"Network access was denied", L"Se denegó el acceso a la red" },
    { L"The operation was cancelled", L"La operación se canceló" },
    { L"The request was not valid", L"La solicitud no era válida" },
    { L"Too many files are open", L"Hay demasiados archivos abiertos" },
    { L"The device reported an error", L"El dispositivo informó un error" },
    { L"The network connection was lost", L"Se perdió la conexión de red" },
    { L"The device is not connected", L"El dispositivo no está conectado" },
    { L"The volume is not recognized", L"El volumen no se reconoce" },
    { L"The operation timed out", L"Se agotó el tiempo de espera" },
    { L"The operation is not supported", L"La operación no es compatible" },
    { L"The operation failed", L"La operación falló" },
    { L"The Windows component library was not initialized",
      L"La biblioteca de componentes de Windows no se inicializó" },
    { L"A required component is not registered", L"Un componente necesario no está registrado" },
    { L"The graphics device was lost", L"Se perdió el dispositivo gráfico" },
    { L"Windows error {}", L"Error de Windows {}" },

    // Detail panel.
    { L"Open with Enter · Reveal with Ctrl+Enter · Copy path with Ctrl+Shift+C",
      L"Abrir con Intro · Mostrar con Ctrl+Intro · Copiar ruta con Ctrl+Mayús+C" },
    { L"Press Ctrl+Alt+Space anywhere to open",
      L"Pulsa Ctrl+Alt+Espacio en cualquier momento para abrir" },
    { L"Search syntax: ext:png, path:Documents, folder:, file:, !draft, \"exact phrase\".",
      L"Sintaxis: ext:png, path:Documents, folder:, file:, !draft, \"frase exacta\"." },
    { L"Names and paths only. File contents are never read.",
      L"Solo nombres y rutas. Nunca se lee el contenido de los archivos." },
    { L"Local index", L"Índice local" },
    { L"No telemetry", L"Sin telemetría" },
    { L"Built for Windows", L"Creado para Windows" },
    { L"Today", L"Hoy" },
    { L"Yesterday", L"Ayer" },
    { L"{} min ago", L"Hace {} min" },
    { L"{} h ago", L"Hace {} h" },
    { L"{} days ago", L"Hace {} días" },

    // Errors and feedback.
    { L"Hotkey unavailable", L"Atajo no disponible" },
    { L"Another app is using Ctrl+Alt+Space.", L"Otra aplicación está usando Ctrl+Alt+Espacio." },
    { L"The index is still building.", L"El índice todavía se está creando." },
    { L"Restart Unforgettable Search as administrator to index the MFT.",
      L"Reinicia Unforgettable Search como administrador para indexar la MFT." },
    { L"Unforgettable Search is already running.", L"Unforgettable Search ya se está ejecutando." },
    { L"Unforgettable Search will keep running in the notification area.",
      L"Unforgettable Search seguirá ejecutándose en el área de notificación." },
    { L"Search folders", L"Carpetas de búsqueda" },
    { L"Indexed folders", L"Carpetas indexadas" },

    // Options page and context menu.
    { L"Options", L"Opciones" },
    { L"Back", L"Atrás" },
    { L"Index", L"Índice" },
    { L"Index source", L"Origen del índice" },
    { L"Exclusions", L"Exclusiones" },
    { L"Excluded items are skipped when indexing and left out of results.",
      L"Los elementos excluidos se omiten al indexar y no aparecen en los resultados." },
    { L"Exclude hidden items", L"Excluir elementos ocultos" },
    { L"Exclude system items", L"Excluir elementos del sistema" },
    { L"Excluded folders", L"Carpetas excluidas" },
    { L"Excluded patterns", L"Patrones excluidos" },
    { L"No excluded folders", L"No hay carpetas excluidas" },
    { L"No excluded patterns", L"No hay patrones excluidos" },
    { L"Add folder…", L"Añadir carpeta…" },
    { L"Add pattern", L"Añadir patrón" },
    { L"Add", L"Añadir" },
    { L"Remove", L"Quitar" },
    { L"Pattern like *.tmp or node_modules", L"Patrón como *.tmp o node_modules" },
    { L"Appearance", L"Apariencia" },
    { L"Theme", L"Tema" },
    { L"Language", L"Idioma" },
    { L"System", L"Sistema" },
    { L"Window", L"Ventana" },
    { L"Exclude this folder", L"Excluir esta carpeta" },
    { L"Exclude parent folder", L"Excluir carpeta contenedora" },
    { L"Exclude this extension", L"Excluir esta extensión" },
    { L"Exclude {} files", L"Excluir archivos {}" },
    { L"Use a name pattern such as *.tmp or node_modules.",
      L"Usa un patrón de nombre como *.tmp o node_modules." },
    { L"That pattern is already excluded.", L"Ese patrón ya está excluido." },
    { L"That folder is already excluded.", L"Esa carpeta ya está excluida." },
    { L"The folder path is not valid.", L"La ruta de la carpeta no es válida." },
    { L"The exclusion limit was reached.", L"Se alcanzó el límite de exclusiones." },
    { L"Exclusion updated. Refreshing the index…",
      L"Exclusión actualizada. Actualizando el índice…" },
    { L"Choose a folder to exclude", L"Elige una carpeta para excluir" },
};

} // namespace

std::wstring_view language_id(Language language) {
    switch (language) {
    case Language::System:
        return L"system";
    case Language::English:
        return L"en";
    case Language::Spanish:
        return L"es";
    }
    return L"system";
}

bool language_from_id(std::wstring_view id, Language& out) {
    if (id == L"system") {
        out = Language::System;
        return true;
    }
    if (id == L"en" || id == L"english") {
        out = Language::English;
        return true;
    }
    if (id == L"es" || id == L"spanish" || id == L"espanol" || id == L"español") {
        out = Language::Spanish;
        return true;
    }
    return false;
}

Language resolve_language(Language language) {
    if (language != Language::System) {
        return language;
    }
    const LANGID ui = GetUserDefaultUILanguage();
    return PRIMARYLANGID(ui) == LANG_SPANISH ? Language::Spanish : Language::English;
}

void set_language(Language language) {
    g_language.store(resolve_language(language), std::memory_order_relaxed);
}

Language language() {
    return g_language.load(std::memory_order_relaxed);
}

std::wstring tr(std::wstring_view english) {
    if (language() == Language::Spanish) {
        const auto found = kSpanish.find(english);
        if (found != kSpanish.end()) {
            return std::wstring(found->second);
        }
    }
    return std::wstring(english);
}

std::wstring tr(std::wstring_view english, std::initializer_list<std::wstring_view> arguments) {
    std::wstring text = tr(english);
    std::size_t position = 0;
    for (const std::wstring_view argument : arguments) {
        const std::size_t placeholder = text.find(L"{}", position);
        if (placeholder == std::wstring::npos) {
            break;
        }
        text.replace(placeholder, 2, argument);
        position = placeholder + argument.size();
    }
    return text;
}

std::wstring count_message(std::size_t count, std::wstring_view singular,
                           std::wstring_view plural) {
    if (count == 1) {
        return tr(singular);
    }
    return tr(plural, { std::to_wstring(count) });
}

} // namespace uf::core

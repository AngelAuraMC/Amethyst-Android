
package com.fafa.launcher

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File

// ==================== COLORS ====================
val Obsidian = Color(0xFF12121C)
val StoneDark = Color(0xFF2A2A38)
val FafaRed = Color(0xFFB71C1C)
val GrassGreen = Color(0xFF5D9B3E)

@Composable
fun FafaTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = GrassGreen, secondary = FafaRed,
            background = Obsidian, surface = StoneDark,
            onPrimary = Color.White, onBackground = Color.White, onSurface = Color.White
        ),
        content = content
    )
}

// ==================== DATA ====================
data class Item(
    val name: String,
    val desc: String,
    val url: String,
    val versions: String = "1.20.1",
    val loader: String = "Fabric",
    val category: String = ""
)

object Catalog {
    val shaders: List<Item> = listOf(
        "Complementary Reimagined","BSL Shaders","SEUS PTGI","Sildur's Vibrant",
        "Rethinking Voxels","Photon Shader","MakeUp Ultra Fast","Chocapic13",
        "Nostalgia Shader","AstraLex","Kappa Shader","Oceano Shaders","Bliss Shader",
        "Derivative Main","Solas Shader","Vanilla Plus","Continuum","IterationT",
        "DrDesten's Shader","Rayo's PT","Kali Shader","Nova Shader","Ymir Shader",
        "Blendium","FastPBR","Lux Shader","Simply Optimized","Insanity Shader",
        "Wisdom Shader","Aurora Shader","Prism Shader","Fractal Shader","Elegant Shader",
        "Zephyr Shader","Cascade Shader","Vintage Shader","Lite Shader",
        "Ultra Fast Shader","Crystal Shader","Eclipse Shader","Dream Shader",
        "Wonderland Shader","Moonlight Shader","Sunset Shader","Starlight Shader",
        "Nebula Shader","Pixel Shader","Crisp Shader","Soft Shader","Mystic Shader"
    ).map {
        Item(it, "Shader pack · Iris/OptiFine", "https://cdn.modrinth.com/shaders/$it.zip",
            "1.8–26.3", "Iris/OptiFine", "Shader")
    }

    val mods: List<Item> = buildList {
        add(Item("Zoom (Zume)","Zoom mod","https://cdn.modrinth.com/zume.jar","1.16–1.21","Fabric","Utility"))
        add(Item("Xaero's Minimap","Mini Map","https://cdn.modrinth.com/xaeros-minimap.jar","1.12–1.21","Fabric/Forge","Map"))
        add(Item("Simple Voice Chat","Voice Chat","https://cdn.modrinth.com/voicechat.jar","1.12–1.21","Fabric/Forge","Multiplayer"))
        val base = listOf(
            "Sodium","Lithium","Iris","OptiFabric","Fabric API","Mod Menu",
            "Cloth Config","JEI","REI","EMI","Mouse Tweaks","Appleskin","Jade","JourneyMap",
            "Create","Farmer's Delight","Biomes O' Plenty","Terralith","Quark","Alex's Mobs",
            "Botania","Mekanism","Thermal Expansion","Applied Energistics","Refined Storage",
            "Tinkers' Construct","Twilight Forest","Backpacks","Waystones","Iron Chests",
            "Storage Drawers","RFTools","Mystical Agriculture","Pam's HarvestCraft"
        )
        base.forEach {
            add(Item(it, "Popular mod",
                "https://cdn.modrinth.com/${it.lowercase().replace(" ", "-")}.jar",
                "1.8–1.21", "Fabric/Forge", "Popular"))
        }
        for (i in 1..165) {
            add(Item("Extra Mod #$i", "Community mod",
                "https://cdn.modrinth.com/mod-extra-$i.jar",
                "1.12–1.21", "Fabric", "Extra"))
        }
    }

    val resourcePacks: List<Item> = buildList {
        val base = listOf(
            "Faithful 32x","Faithful 64x","PureBDcraft","John Smith Legacy",
            "Sphax","Dandelion","Bare Bones","Plastic","Soartex Fanver","Lithos",
            "DokuCraft","oCd","Mizuno's 16 Craft","Isabella","Stay True","Patrix",
            "Excalibur","Wolfhound","Radiant Pixels","Better Default"
        )
        base.forEach {
            add(Item(it, "Resource pack",
                "https://cdn.modrinth.com/${it.lowercase().replace(" ", "-")}.zip",
                "1.8–1.21", "—", "Resource"))
        }
        for (i in 1..185) {
            add(Item("Resource Pack #$i", "Community pack",
                "https://cdn.modrinth.com/rp-$i.zip",
                "1.12–1.21", "—", "Extra"))
        }
    }
}

// ==================== DOWNLOAD ====================
object DownloadManager {
    private val client = OkHttpClient()
    private val installed = mutableListOf<Item>()

    fun installedItems(): List<Item> = installed

    suspend fun download(ctx: Context, item: Item): Boolean = withContext(Dispatchers.IO) {
        try {
            val dir = when (item.category) {
                "Shader" -> File(ctx.filesDir, "shaderpacks")
                "Resource" -> File(ctx.filesDir, "resourcepacks")
                else -> File(ctx.filesDir, "mods")
            }.apply { mkdirs() }

            val ext = if (item.url.endsWith(".zip")) "zip" else "jar"
            val file = File(dir, item.name.replace(" ", "_") + "." + ext)

            client.newCall(Request.Builder().url(item.url).build()).execute().use { r ->
                if (!r.isSuccessful) return@withContext false
                r.body!!.byteStream().use { input ->
                    file.outputStream().use { input.copyTo(it) }
                }
            }
            installed.add(item)
            true
        } catch (e: Exception) {
            e.printStackTrace()
            false
        }
    }
}

// ==================== GAME LAUNCHER ====================
object GameLauncher {
    fun launch(version: String, loader: String) {
        // TODO: أضف نواة ZalithLauncher2 هنا لتشغيل اللعبة فعلياً
        println("FAFA: launch MC $version ($loader)")
    }
}

// ==================== MAIN ====================
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            FafaTheme {
                var screen by remember { mutableStateOf("splash") }
                when (screen) {
                    "splash" -> SplashScreen { screen = "home" }
                    "home" -> HomeScreen(
                        onPlay = { screen = "play" },
                        onMods = { screen = "mods" },
                        onResource = { screen = "resources" },
                        onShaders = { screen = "shaders" },
                        onInstall = { screen = "install" },
                        onSettings = { screen = "settings" },
                        onSkin = { screen = "skin" }
                    )
                    "play" -> PlayScreen { screen = "home" }
                    "mods" -> ModsScreen { screen = "home" }
                    "resources" -> ResourceScreen { screen = "home" }
                    "shaders" -> ShaderScreen { screen = "home" }
                    "install" -> InstallScreen { screen = "home" }
                    "settings" -> SettingsScreen(
                        onBack = { screen = "home" },
                        onControls = { screen = "controls" },
                        onAccount = { screen = "account" }
                    )
                    "controls" -> ControlsScreen { screen = "settings" }
                    "account" -> AccountScreen { screen = "settings" }
                    "skin" -> SkinScreen { screen = "home" }
                }
            }
        }
    }
}

// ==================== SPLASH ====================
@Composable
fun SplashScreen(onDone: () -> Unit) {
    LaunchedEffect(Unit) { delay(2500); onDone() }
    Box(Modifier.fillMaxSize().background(Color.Black)) {
        Image(painterResource(R.drawable.splash_bg), null,
            Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        Text("FAFA LAUNCHER", Modifier.align(Alignment.BottomCenter).padding(32.dp),
            color = Color.White, fontSize = 30.sp, fontWeight = FontWeight.ExtraBold)
    }
}

// ==================== HOME ====================
@Composable
fun HomeScreen(
    onPlay: () -> Unit, onMods: () -> Unit, onResource: () -> Unit,
    onShaders: () -> Unit, onInstall: () -> Unit, onSettings: () -> Unit, onSkin: () -> Unit
) {
    Box(Modifier.fillMaxSize().background(Obsidian)) {
        Text("FAFA LAUNCHER", Modifier.align(Alignment.TopStart).padding(16.dp),
            color = Color.White, fontWeight = FontWeight.Bold, fontSize = 20.sp)

        Row(Modifier.align(Alignment.TopEnd).padding(16.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Text("Player", color = Color.White, fontSize = 15.sp)
            Spacer(Modifier.width(8.dp))
            Image(painterResource(R.drawable.player_head), "head",
                Modifier.size(48.dp).clip(CircleShape), contentScale = ContentScale.Crop)
        }

        Card(Modifier.align(Alignment.Center).size(300.dp, 180.dp)
            .clickable { onPlay() }, shape = RoundedCornerShape(16.dp)) {
            Box {
                Image(painterResource(R.drawable.play_bg), null,
                    Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
                Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.35f)))
                Text("PLAY", Modifier.align(Alignment.Center),
                    color = Color.White, fontSize = 44.sp, fontWeight = FontWeight.ExtraBold)
            }
        }

        Row(Modifier.align(Alignment.BottomCenter).padding(16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            SmallBtn("MODS", onMods)
            SmallBtn("PACKS", onResource)
            SmallBtn("SHADERS", onShaders)
            SmallBtn("INSTALL", onInstall)
            SmallBtn("SKIN", onSkin)
        }
        IconButton(onClick = onSettings,
            modifier = Modifier.align(Alignment.BottomEnd).padding(8.dp)) {
            Icon(Icons.Default.Settings, null, tint = Color.White)
        }
    }
}

@Composable
private fun SmallBtn(label: String, onClick: () -> Unit) {
    Button(onClick = onClick, contentPadding = PaddingValues(8.dp)) {
        Text(label, fontSize = 11.sp)
    }
}

// ==================== PLAY ====================
@Composable
fun PlayScreen(onBack: () -> Unit) {
    var version by remember { mutableStateOf("1.20.1") }
    var loader by remember { mutableStateOf("Vanilla") }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Box(Modifier.fillMaxWidth().height(170.dp).clip(RoundedCornerShape(12.dp))) {
            Image(painterResource(R.drawable.play_bg), null,
                Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        }
        Spacer(Modifier.height(16.dp))
        Text("Version", color = Color.White)
        Dropdown(listOf("1.8.9","1.12.2","1.16.5","1.20.1","1.21.1","26.3"), version) { version = it }
        Spacer(Modifier.height(12.dp))
        Text("Loader", color = Color.White)
        Dropdown(listOf("Vanilla","Fabric","Forge"), loader) { loader = it }
        Spacer(Modifier.weight(1f))
        Button(onClick = { GameLauncher.launch(version, loader) },
            modifier = Modifier.fillMaxWidth().height(64.dp),
            colors = ButtonDefaults.buttonColors(containerColor = GrassGreen)) {
            Text("START", fontSize = 22.sp, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
fun Dropdown(options: List<String>, selected: String, onSelect: (String) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        OutlinedButton(onClick = { open = true }, modifier = Modifier.fillMaxWidth()) {
            Text(selected, color = Color.White)
        }
        DropdownMenu(open, { open = false }) {
            options.forEach { o ->
                DropdownMenuItem(text = { Text(o) },
                    onClick = { onSelect(o); open = false })
            }
        }
    }
}

// ==================== LIBRARY ====================
@Composable
fun ModsScreen(onBack: () -> Unit) {
    val ctx = LocalContext.current
    var q by remember { mutableStateOf("") }
    val scope = rememberCoroutineScope()
    val filtered = Catalog.mods.filter { it.name.contains(q, true) }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("MODS (${Catalog.mods.size})", fontSize = 22.sp, color = Color.White)
        OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth(), label = { Text("Search") })
        LazyColumn {
            items(filtered) { m ->
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(m.name, color = Color.White)
                        Text("${m.versions} · ${m.loader}", fontSize = 11.sp, color = Color.Gray)
                    }
                    Button(onClick = { scope.launch { DownloadManager.download(ctx, m) } }) {
                        Text("DOWNLOAD")
                    }
                }
            }
        }
    }
}

@Composable
fun ResourceScreen(onBack: () -> Unit) {
    val ctx = LocalContext.current
    var q by remember { mutableStateOf("") }
    val scope = rememberCoroutineScope()
    val filtered = Catalog.resourcePacks.filter { it.name.contains(q, true) }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("RESOURCE PACKS (${Catalog.resourcePacks.size})", fontSize = 22.sp, color = Color.White)
        OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth(), label = { Text("Search") })
        LazyColumn {
            items(filtered) { m ->
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(m.name, color = Color.White)
                        Text(m.versions, fontSize = 11.sp, color = Color.Gray)
                    }
                    Button(onClick = { scope.launch { DownloadManager.download(ctx, m) } }) {
                        Text("DOWNLOAD")
                    }
                }
            }
        }
    }
}

@Composable
fun ShaderScreen(onBack: () -> Unit) {
    val ctx = LocalContext.current
    var q by remember { mutableStateOf("") }
    val scope = rememberCoroutineScope()
    val filtered = Catalog.shaders.filter { it.name.contains(q, true) }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("SHADERS (${Catalog.shaders.size})", fontSize = 22.sp, color = Color.White)
        OutlinedTextField(q, { q = it }, Modifier.fillMaxWidth(), label = { Text("Search") })
        LazyColumn {
            items(filtered) { m ->
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(m.name, color = Color.White)
                        Text("${m.versions} · ${m.loader}", fontSize = 11.sp, color = Color.Gray)
                    }
                    Button(onClick = { scope.launch { DownloadManager.download(ctx, m) } }) {
                        Text("DOWNLOAD")
                    }
                }
            }
        }
    }
}

// ==================== INSTALL ====================
@Composable
fun InstallScreen(onBack: () -> Unit) {
    val items = DownloadManager.installedItems()
    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("INSTALLED (${items.size})", fontSize = 22.sp, color = Color.White)
        if (items.isEmpty()) Text("Nothing downloaded yet.", color = Color.Gray)
        LazyColumn {
            items(items) { i ->
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp)) {
                    Text(i.name, Modifier.weight(1f), color = Color.White)
                    Text(i.category, fontSize = 11.sp, color = Color.Gray)
                }
            }
        }
    }
}

// ==================== SETTINGS ====================
@Composable
fun SettingsScreen(onBack: () -> Unit, onControls: () -> Unit, onAccount: () -> Unit) {
    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("SETTINGS", fontSize = 24.sp, color = Color.White)
        Spacer(Modifier.height(24.dp))
        Button(onClick = onControls, Modifier.fillMaxWidth().height(56.dp)) {
            Text("CONTROLS", fontSize = 18.sp)
        }
        Spacer(Modifier.height(12.dp))
        Button(onClick = onAccount, Modifier.fillMaxWidth().height(56.dp)) {
            Text("ACCOUNT", fontSize = 18.sp)
        }
    }
}

// ==================== CONTROLS ====================
private val controlsItems = listOf(
    "MCPE (Default)",
    "GoyControl",
    "Layout Editor & Preset Profiles",
    "Customize Controls",
    "Preset Selector",
    "Copy Preset",
    "Edit Preset Name & Description",
    "Export Active Control Preset (JSON)",
    "Camera Look & Aiming Sensitivity"
)

@Composable
fun ControlsScreen(onBack: () -> Unit) {
    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("CONTROLS", fontSize = 24.sp, color = Color.White)
        LazyColumn {
            items(controlsItems) { c ->
                ListItem(headlineContent = { Text(c, color = Color.White) })
            }
        }
    }
}

// ==================== ACCOUNT ====================
@Composable
fun AccountScreen(onBack: () -> Unit) {
    val ctx = LocalContext.current
    var offlineName by remember { mutableStateOf("") }
    var saved by remember { mutableStateOf(listOf<String>()) }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("ACCOUNT", fontSize = 24.sp, color = Color.White)
        Spacer(Modifier.height(12.dp))

        Button(onClick = {
            ctx.startActivity(Intent(Intent.ACTION_VIEW,
                Uri.parse("https://login.live.com")))
        }, Modifier.fillMaxWidth()) { Text("Microsoft") }

        Spacer(Modifier.height(8.dp))

        Button(onClick = {
            ctx.startActivity(Intent(Intent.ACTION_VIEW,
                Uri.parse("https://ely.by")))
        }, Modifier.fillMaxWidth()) { Text("Ely.by") }

        Spacer(Modifier.height(8.dp))

        OutlinedTextField(offlineName, { offlineName = it }, Modifier.fillMaxWidth(),
            label = { Text("Offline Username") })

        Button(onClick = {
            if (offlineName.isNotBlank()) saved = saved + offlineName
        }, Modifier.fillMaxWidth()) { Text("Use Offline") }

        Spacer(Modifier.height(12.dp))
        Text("Saved Accounts", color = Color.White)
        saved.forEach { Text("• $it", color = Color.White) }
    }
}

// ==================== SKIN ====================
@Composable
fun SkinScreen(onBack: () -> Unit) {
    val ctx = LocalContext.current
    var skinPath by remember { mutableStateOf<String?>(null) }
    var capePath by remember { mutableStateOf<String?>(null) }

    val pickSkin = rememberLauncherForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { r ->
        if (r.resultCode == android.app.Activity.RESULT_OK) {
            val uri = r.data?.data ?: return@rememberLauncherForActivityResult
            val f = File(ctx.filesDir, "skin.png")
            ctx.contentResolver.openInputStream(uri)!!.use { i ->
                f.outputStream().use { i.copyTo(it) }
            }
            skinPath = f.absolutePath
        }
    }
    val pickCape = rememberLauncherForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { r ->
        if (r.resultCode == android.app.Activity.RESULT_OK) {
            val uri = r.data?.data ?: return@rememberLauncherForActivityResult
            val f = File(ctx.filesDir, "cape.png")
            ctx.contentResolver.openInputStream(uri)!!.use { i ->
                f.outputStream().use { i.copyTo(it) }
            }
            capePath = f.absolutePath
        }
    }

    Column(Modifier.fillMaxSize().background(Obsidian).padding(16.dp)) {
        Text("SKIN & CAPE", fontSize = 24.sp, color = Color.White)
        Spacer(Modifier.height(16.dp))
        Button(onClick = {
            pickSkin.launch(Intent(Intent.ACTION_GET_CONTENT).apply { type = "image/*" })
        }, Modifier.fillMaxWidth()) { Text("Import Skin (PNG)") }
        skinPath?.let { Text("Skin: $it", fontSize = 11.sp, color = Color.Gray) }

        Spacer(Modifier.height(12.dp))
        Button(onClick = {
            pickCape.launch(Intent(Intent.ACTION_GET_CONTENT).apply { type = "image/*" })
        }, Modifier.fillMaxWidth()) { Text("Import Cape (PNG)") }
        capePath?.let { Text("Cape: $it", fontSize = 11.sp, color = Color.Gray) }
    }
}

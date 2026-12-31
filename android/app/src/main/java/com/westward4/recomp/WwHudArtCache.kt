package com.westward4.recomp

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorMatrixColorFilter
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.graphics.drawable.Drawable

/**
 * Loads and caches 100% genuine hand-painted Sandlot Games HUD textures extracted from
 * game.ww4 & common.ww4 into assets/ww4/ui_skin/ at APK build time, with crisp 9-slice
 * rendering so iron corner brackets, wooden barrel rings, and square nails never stretch.
 */
internal object WwHudArtCache {

    @Volatile
    private var initialized = false

    // Native Westward IV HUD frames & surfaces
    var minimapRing: Bitmap? = null; private set
    var leatherBg: Bitmap? = null; private set
    var woodTile: Bitmap? = null; private set
    var menuBtnIdle: Bitmap? = null; private set
    var menuBtnDown: Bitmap? = null; private set
    var menuBtnFocus: Bitmap? = null; private set
    var menuPanel: Bitmap? = null; private set
    var plankBtnIdle: Bitmap? = null; private set
    var plankBtnFocus: Bitmap? = null; private set

    // Native Westward IV hand-painted icons
    var iconHero: Bitmap? = null; private set
    var iconRotUp: Bitmap? = null; private set
    var iconRotFocus: Bitmap? = null; private set
    var iconRotDown: Bitmap? = null; private set
    var iconShift: Bitmap? = null; private set
    var iconOrder: Bitmap? = null; private set
    var iconPlace: Bitmap? = null; private set
    var iconCancel: Bitmap? = null; private set

    val serifBold: Typeface = Typeface.create(Typeface.SERIF, Typeface.BOLD)

    private val bmpPaint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val crimsonPaint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG).apply {
        colorFilter = ColorMatrixColorFilter(
            floatArrayOf(
                1.08f, 0f,    0f,    0f,  22f,
                0f,    0.42f, 0f,    0f, -10f,
                0f,    0f,    0.34f, 0f, -12f,
                0f,    0f,    0f,    1f,   0f
            )
        )
    }
    private val shadowPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#8A0A0401")
        style = Paint.Style.FILL
    }
    private val fallbackIdle = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.parseColor("#FFD29B47") }
    private val fallbackDown = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.parseColor("#FFDFAA56") }
    private val fallbackFocus = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.parseColor("#FFF4DE8A") }
    private val fallbackCrimson = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.parseColor("#FFA63A28") }
    private val fallbackBorder = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#FF2A1407")
        style = Paint.Style.STROKE
    }

    private val sRect = Rect()
    private val dRect = RectF()
    private val tmpShadow = RectF()

    enum class PlaqueStyle { IDLE, PRESSED, FOCUS, CRIMSON }

    fun init(context: Context) {
        if (initialized) return
        synchronized(this) {
            if (initialized) return
            val am = context.assets
            minimapRing   = decodeAsset(am, "ww4/ui_skin/minimap_ring.png")
            leatherBg     = decodeAsset(am, "ww4/ui_skin/leatherbackground.jpg")
            woodTile      = decodeAsset(am, "ww4/ui_skin/buildingbutton.jpg")
            menuBtnIdle   = decodeAsset(am, "ww4/ui_skin/menubtn.png")
            menuBtnDown   = decodeAsset(am, "ww4/ui_skin/menubtndown.png")
            menuBtnFocus  = decodeAsset(am, "ww4/ui_skin/menubtnfocus.png")
            menuPanel     = decodeAsset(am, "ww4/ui_skin/menupanel.jpg")
            plankBtnIdle  = decodeAsset(am, "ww4/ui_skin/mainmenubtn1.png")
            plankBtnFocus = decodeAsset(am, "ww4/ui_skin/mainmenubtn1focus.png")

            iconHero      = decodeAsset(am, "ww4/ui_skin/icon_hero.png")
            iconRotUp     = decodeAsset(am, "ww4/ui_skin/icon_rot_up.png")
            iconRotFocus  = decodeAsset(am, "ww4/ui_skin/icon_rot_focus.png")
            iconRotDown   = decodeAsset(am, "ww4/ui_skin/icon_rot_down.png")
            iconShift     = decodeAsset(am, "ww4/ui_skin/icon_shift.png")
            iconOrder     = decodeAsset(am, "ww4/ui_skin/icon_order.png")
            iconPlace     = decodeAsset(am, "ww4/ui_skin/icon_place.png")
            iconCancel    = decodeAsset(am, "ww4/ui_skin/icon_cancel.png")
            initialized = true
        }
    }

    private fun decodeAsset(am: android.content.res.AssetManager, path: String): Bitmap? {
        return try {
            am.open(path).use { BitmapFactory.decodeStream(it) }
        } catch (_: Exception) {
            null
        }
    }

    fun makeLeatherShader(scale: Float = 1f): BitmapShader? {
        val bmp = leatherBg ?: return null
        return BitmapShader(bmp, Shader.TileMode.MIRROR, Shader.TileMode.MIRROR).apply {
            if (scale != 1f) {
                val m = Matrix()
                m.setScale(scale, scale)
                setLocalMatrix(m)
            }
        }
    }

    fun makeWoodTileShader(scale: Float = 1f): BitmapShader? {
        val bmp = woodTile ?: return null
        return BitmapShader(bmp, Shader.TileMode.MIRROR, Shader.TileMode.MIRROR).apply {
            if (scale != 1f) {
                val m = Matrix()
                m.setScale(scale, scale)
                setLocalMatrix(m)
            }
        }
    }

    /** Crisp 9-slice bitmap drawer preserving corner hardware (iron brackets, nails, bezels). */
    fun drawNineSlice(
        canvas: Canvas,
        bmp: Bitmap,
        dst: RectF,
        srcL: Int,
        srcT: Int,
        srcR: Int,
        srcB: Int,
        dstL: Float,
        dstT: Float,
        dstR: Float,
        dstB: Float,
        paint: Paint = bmpPaint
    ) {
        val bw = bmp.width
        val bh = bmp.height
        val cl = dstL.coerceAtMost(dst.width() * 0.45f)
        val cr = dstR.coerceAtMost(dst.width() * 0.45f)
        val ct = dstT.coerceAtMost(dst.height() * 0.45f)
        val cb = dstB.coerceAtMost(dst.height() * 0.45f)

        val sx = intArrayOf(0, srcL, bw - srcR, bw)
        val sy = intArrayOf(0, srcT, bh - srcB, bh)
        val dx = floatArrayOf(dst.left, dst.left + cl, dst.right - cr, dst.right)
        val dy = floatArrayOf(dst.top, dst.top + ct, dst.bottom - cb, dst.bottom)

        for (row in 0..2) {
            if (dy[row + 1] <= dy[row] || sy[row + 1] <= sy[row]) continue
            for (col in 0..2) {
                if (dx[col + 1] <= dx[col] || sx[col + 1] <= sx[col]) continue
                sRect.set(sx[col], sy[row], sx[col + 1], sy[row + 1])
                dRect.set(dx[col], dy[row], dx[col + 1], dy[row + 1])
                canvas.drawBitmap(bmp, sRect, dRect, paint)
            }
        }
    }

    /**
     * Draws an authentic Westward IV iron-bracket wooden plaque (`menubtn.png` / `menubtndown` /
     * `menubtnfocus`) using true 9-slice scaling so the 4 hand-inked corner brackets stay crisp
     * and un-squished on both square 56dp plaques and rectangular buttons.
     */
    fun drawMenuButtonPlaque(
        canvas: Canvas,
        dst: RectF,
        style: PlaqueStyle,
        density: Float
    ) {
        val r = 6f * density
        tmpShadow.set(dst.left + 1f * density, dst.top + 2.5f * density, dst.right + 1f * density, dst.bottom + 2.5f * density)
        canvas.drawRoundRect(tmpShadow, r, r, shadowPaint)

        val bmp = when (style) {
            PlaqueStyle.IDLE -> menuBtnIdle
            PlaqueStyle.PRESSED -> menuBtnDown ?: menuBtnIdle
            PlaqueStyle.FOCUS -> menuBtnFocus ?: menuBtnIdle
            PlaqueStyle.CRIMSON -> menuBtnDown ?: menuBtnIdle
        }

        if (bmp != null) {
            // WW4 menubtn.png is 227x55 with symmetric 32x12 riveted dark-iron corner caps
            val capW = (dst.width() * 0.24f).coerceIn(10f * density, 16f * density)
            val capH = (capW * (12f / 32f)).coerceIn(5f * density, dst.height() * 0.30f)
            val paint = if (style == PlaqueStyle.CRIMSON) crimsonPaint else bmpPaint
            drawNineSlice(canvas, bmp, dst, 32, 12, 32, 12, capW, capH, capW, capH, paint)
        } else {
            val fill = when (style) {
                PlaqueStyle.IDLE -> fallbackIdle
                PlaqueStyle.PRESSED -> fallbackDown
                PlaqueStyle.FOCUS -> fallbackFocus
                PlaqueStyle.CRIMSON -> fallbackCrimson
            }
            canvas.drawRoundRect(dst, r, r, fill)
            fallbackBorder.strokeWidth = 1.8f * density
            canvas.drawRoundRect(dst, r, r, fallbackBorder)
        }
    }

    /** Draw a bitmap aspect-preserved inside a target center & max box size. */
    fun drawIconCentered(
        canvas: Canvas,
        bmp: Bitmap,
        cx: Float,
        cy: Float,
        maxW: Float,
        maxH: Float
    ) {
        val bw = bmp.width.toFloat().coerceAtLeast(1f)
        val bh = bmp.height.toFloat().coerceAtLeast(1f)
        val sc = minOf(maxW / bw, maxH / bh)
        val dw = bw * sc
        val dh = bh * sc
        sRect.set(0, 0, bmp.width, bmp.height)
        dRect.set(cx - dw * 0.5f, cy - dh * 0.5f, cx + dw * 0.5f, cy + dh * 0.5f)
        canvas.drawBitmap(bmp, sRect, dRect, bmpPaint)
    }

    /**
     * Drawable backed by Westward IV's real `menupanel.png` (hand-inked wooden frame with
     * square iron nails & warm saddle-leather interior), rendered via crisp 9-slice.
     */
    class MenuPanelDrawable(
        private val density: Float,
        private val capDp: Float = 16f
    ) : Drawable() {

        private val rect = RectF()
        private val fallbackBg = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.parseColor("#FF7A4420") }
        private val fallbackFrame = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.parseColor("#FF2A1407")
            style = Paint.Style.STROKE
            strokeWidth = 2.4f * density
        }

        override fun draw(canvas: Canvas) {
            val b = bounds
            if (b.width() <= 4 || b.height() <= 4) return
            rect.set(b.left.toFloat(), b.top.toFloat(), b.right.toFloat(), b.bottom.toFloat())
            val bmp = menuPanel
            if (bmp != null) {
                // WW4 menupanel.jpg is 743x500: uniform warm oak frame with 78x72 bolted iron
                // corner brackets on all 4 corners and ~34px wooden rails.
                val sideCap = (capDp * 1.45f * density).coerceAtMost(rect.width() * 0.28f)
                val vertCap = (capDp * 1.35f * density).coerceAtMost(rect.height() * 0.22f)
                drawNineSlice(canvas, bmp, rect, 78, 72, 78, 72, sideCap, vertCap, sideCap, vertCap)
            } else {
                val r = 10f * density
                canvas.drawRoundRect(rect, r, r, fallbackBg)
                canvas.drawRoundRect(rect, r, r, fallbackFrame)
            }
        }

        override fun setAlpha(alpha: Int) { invalidateSelf() }
        override fun setColorFilter(colorFilter: android.graphics.ColorFilter?) { invalidateSelf() }
        @Deprecated("Deprecated in Java")
        override fun getOpacity(): Int = android.graphics.PixelFormat.TRANSLUCENT
    }

    /**
     * Drawable backed by Westward IV's real `mainmenubutton.png` / `mainmenufocus.png`
     * (hand-inked wooden plank with leather straps & square iron nails — exact Main Menu art!).
     */
    class PlankButtonDrawable(
        private val density: Float
    ) : Drawable() {

        private val rect = RectF()
        private var pressed = false

        override fun isStateful(): Boolean = true

        override fun onStateChange(state: IntArray): Boolean {
            val p = state.contains(android.R.attr.state_pressed)
            if (p != pressed) {
                pressed = p
                invalidateSelf()
                return true
            }
            return false
        }

        override fun draw(canvas: Canvas) {
            val b = bounds
            if (b.width() <= 4 || b.height() <= 4) return
            rect.set(b.left.toFloat(), b.top.toFloat(), b.right.toFloat(), b.bottom.toFloat())
            val bmp = if (pressed) (plankBtnFocus ?: plankBtnIdle) else plankBtnIdle
            if (bmp != null) {
                // WW4 mainmenubtn1.png is 212x72 (symmetric): 42px scrolled wrought-iron ends
                // on both left and right, 18px top border, 20px bottom scrolled brackets.
                val sideW = (rect.height() * (42f / 72f)).coerceAtMost(rect.width() * 0.26f)
                val topH = (rect.height() * (18f / 72f)).coerceAtMost(10f * density)
                val botH = (rect.height() * (20f / 72f)).coerceAtMost(11f * density)
                drawNineSlice(canvas, bmp, rect, 42, 18, 42, 20, sideW, topH, sideW, botH)
            } else {
                drawMenuButtonPlaque(
                    canvas,
                    rect,
                    if (pressed) PlaqueStyle.FOCUS else PlaqueStyle.IDLE,
                    density
                )
            }
        }

        override fun setAlpha(alpha: Int) { invalidateSelf() }
        override fun setColorFilter(colorFilter: android.graphics.ColorFilter?) { invalidateSelf() }
        @Deprecated("Deprecated in Java")
        override fun getOpacity(): Int = android.graphics.PixelFormat.TRANSLUCENT
    }

    /**
     * Drawable for the right-edge pull tabs (`‹` Quick Menu and `↩` Back / Menu) using
     * the left iron-bracket edge of Westward IV's `menubtn.png` so they blend naturally
     * with the top HUD bar.
     */
    class EdgeTabDrawable(
        private val density: Float
    ) : Drawable() {

        private val rect = RectF()
        private val clipPath = Path()
        private var pressed = false

        override fun isStateful(): Boolean = true

        override fun onStateChange(state: IntArray): Boolean {
            val p = state.contains(android.R.attr.state_pressed)
            if (p != pressed) {
                pressed = p
                invalidateSelf()
                return true
            }
            return false
        }

        override fun draw(canvas: Canvas) {
            val b = bounds
            if (b.width() <= 4 || b.height() <= 4) return
            rect.set(b.left.toFloat(), b.top.toFloat(), b.right.toFloat() + 10f * density, b.bottom.toFloat())
            val r = 7f * density
            clipPath.reset()
            clipPath.addRoundRect(
                RectF(b.left.toFloat(), b.top.toFloat(), b.right.toFloat(), b.bottom.toFloat()),
                floatArrayOf(r, r, 0f, 0f, 0f, 0f, r, r),
                Path.Direction.CW
            )
            canvas.save()
            canvas.clipPath(clipPath)
            drawMenuButtonPlaque(
                canvas,
                rect,
                if (pressed) PlaqueStyle.FOCUS else PlaqueStyle.IDLE,
                density
            )
            canvas.restore()
        }

        override fun setAlpha(alpha: Int) { invalidateSelf() }
        override fun setColorFilter(colorFilter: android.graphics.ColorFilter?) { invalidateSelf() }
        @Deprecated("Deprecated in Java")
        override fun getOpacity(): Int = android.graphics.PixelFormat.TRANSLUCENT
    }

    /** Drawable for rectangular `menubtn.png` / `menubtnfocus.png` buttons (used in Floating IME). */
    class MenuButtonDrawable(
        private val density: Float,
        private val baseStyle: PlaqueStyle = PlaqueStyle.IDLE
    ) : Drawable() {

        private val rect = RectF()
        private var pressed = false

        override fun isStateful(): Boolean = true

        override fun onStateChange(state: IntArray): Boolean {
            val p = state.contains(android.R.attr.state_pressed)
            if (p != pressed) {
                pressed = p
                invalidateSelf()
                return true
            }
            return false
        }

        override fun draw(canvas: Canvas) {
            val b = bounds
            if (b.width() <= 4 || b.height() <= 4) return
            rect.set(
                b.left + 1f * density,
                b.top + 1f * density,
                b.right - 1f * density,
                b.bottom - 2f * density
            )
            val st = if (pressed && baseStyle == PlaqueStyle.IDLE) PlaqueStyle.PRESSED else baseStyle
            drawMenuButtonPlaque(canvas, rect, st, density)
        }

        override fun setAlpha(alpha: Int) { invalidateSelf() }
        override fun setColorFilter(colorFilter: android.graphics.ColorFilter?) { invalidateSelf() }
        @Deprecated("Deprecated in Java")
        override fun getOpacity(): Int = android.graphics.PixelFormat.TRANSLUCENT
    }
}

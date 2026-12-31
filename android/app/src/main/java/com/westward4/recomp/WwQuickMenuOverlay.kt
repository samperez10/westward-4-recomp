package com.westward4.recomp

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Color
import android.os.Handler
import android.os.Looper
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.animation.DecelerateInterpolator
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView

/**
 * Authentic Westward IV Quick Menu & Right-Edge Back/Menu Tab:
 *  - Top-right `‹` tab (`menubtn.png` wood + iron bracket) toggles the `menupanel.png` leather
 *    drawer with 7 Android-port-only controls skinned with `mainmenubutton.png` wooden planks.
 *  - Matching `↩` Back/Menu tab cleanly below `‹` gives 1-tap ESC/Back on gesture-nav devices
 *    where Android's system nav bar is hidden in immersive fullscreen.
 */
class WwQuickMenuOverlay(
    context: Context,
    initialViewMode: Int = 0,
    initialPerfMode: Boolean = false,
    initialTouchPad: Boolean = true,
    initialTwoFingerOrbit: Boolean = false,
    initialCamSpeedLevel: Int = 1,
    initialShowFps: Boolean = false,
    private val onCycleViewMode: (Int) -> Unit,
    private val onTogglePerfMode: (Boolean) -> Unit,
    private val onToggleTouchPad: (Boolean) -> Unit,
    private val onToggleTwoFingerOrbit: (Boolean) -> Unit,
    private val onCycleCamSpeed: (Int) -> Unit,
    private val onToggleFps: (Boolean) -> Unit,
    private val onOpenHelp: () -> Unit,
    private val onBackTap: () -> Unit
) : FrameLayout(context) {

    private var viewMode = initialViewMode.coerceIn(0, 2)
    private var perfMode = initialPerfMode
    private var touchPadEnabled = initialTouchPad
    private var twoFingerOrbit = initialTwoFingerOrbit
    private var camSpeedLevel = initialCamSpeedLevel.coerceIn(0, 2)
    private var showFps = initialShowFps
    private var expanded = false

    private val handler = Handler(Looper.getMainLooper())
    private val density = resources.displayMetrics.density
    private lateinit var tabView: TextView
    private lateinit var backTabView: TextView
    private lateinit var drawerView: LinearLayout
    private lateinit var btnViewMode: TextView
    private lateinit var btnPerfMode: TextView
    private lateinit var btnTouchPad: TextView
    private lateinit var btnTwoFinger: TextView
    private lateinit var btnCamSpeed: TextView
    private lateinit var btnFps: TextView

    private val fadeTabRunnable = Runnable {
        if (!expanded) {
            tabView.animate().alpha(0.42f).setDuration(350).start()
            backTabView.animate().alpha(0.42f).setDuration(350).start()
        }
    }

    private fun dp(v: Int): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v.toFloat(), resources.displayMetrics).toInt()

    private fun viewModeLabel(): String = when (viewMode) {
        1 -> "View: Wide 16:9"
        2 -> "View: Full Wide"
        else -> "View: Classic 4:3"
    }

    private fun camSpeedLabel(): String = when (camSpeedLevel) {
        0 -> "Cam Speed: Slow"
        2 -> "Cam Speed: Fast"
        else -> "Cam Speed: Normal"
    }

    private fun twoFingerLabel(): String =
        if (twoFingerOrbit) "2-Finger: 3D Orbit" else "2-Finger: Pan Map"

    init {
        isClickable = false
        isFocusable = false

        // Top-right Quick Menu pull-tab (`menubtn.png` iron-bracket wood)
        tabView = TextView(context).apply {
            text = "‹"
            contentDescription = "Open Quick Menu"
            setTextColor(WwUiTokens.inkDark)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
            typeface = WwHudArtCache.serifBold
            gravity = Gravity.CENTER
            background = WwHudArtCache.EdgeTabDrawable(density)
            setOnClickListener { toggleDrawer() }
        }
        addView(tabView, LayoutParams(dp(30), dp(52)).apply {
            gravity = Gravity.END or Gravity.TOP
            topMargin = dp(10)
        })

        // Matching 1-tap Back / Menu (ESC) tab right below `‹` for hidden-nav-bar phones
        backTabView = TextView(context).apply {
            text = "↩"
            contentDescription = "Back or Menu"
            setTextColor(WwUiTokens.inkDark)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            typeface = WwHudArtCache.serifBold
            gravity = Gravity.CENTER
            background = WwHudArtCache.EdgeTabDrawable(density)
            setOnTouchListener { v, ev ->
                when (ev.actionMasked) {
                    MotionEvent.ACTION_DOWN -> {
                        handler.removeCallbacks(fadeTabRunnable)
                        v.animate().cancel()
                        v.alpha = 0.98f
                        v.animatePressScale(true)
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        v.animatePressScale(false)
                        scheduleFade()
                    }
                }
                false
            }
            setOnClickListener { onBackTap() }
        }
        addView(backTabView, LayoutParams(dp(30), dp(44)).apply {
            gravity = Gravity.END or Gravity.TOP
            topMargin = dp(68)
        })

        // Authentic `menupanel.jpg` warm oak frame with bolted iron corner plates
        drawerView = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            visibility = View.GONE
            setPadding(dp(16), dp(14), dp(16), dp(16))
            background = WwHudArtCache.MenuPanelDrawable(density, capDp = 16f)
            elevation = dp(10).toFloat()
            setOnTouchListener { _, _ -> true }
        }

        val header = TextView(context).apply {
            text = "WESTWARD IV"
            setTextColor(Color.parseColor("#FFFFE9B8"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f)
            typeface = WwHudArtCache.serifBold
            letterSpacing = 0.14f
            setShadowLayer(2f * density, 0f, 1.2f * density, Color.parseColor("#DD1B0A03"))
            gravity = Gravity.CENTER
            setPadding(0, dp(2), 0, dp(10))
        }
        drawerView.addView(header)

        btnViewMode = makeItem(viewModeLabel()) {
            viewMode = (viewMode + 1) % 3
            btnViewMode.text = viewModeLabel()
            onCycleViewMode(viewMode)
        }
        btnPerfMode = makeItem(if (perfMode) "Perf Mode: ON (75%)" else "Perf Mode: OFF") {
            perfMode = !perfMode
            btnPerfMode.text = if (perfMode) "Perf Mode: ON (75%)" else "Perf Mode: OFF"
            onTogglePerfMode(perfMode)
        }
        btnTouchPad = makeItem(if (touchPadEnabled) "Touch Pad: ON" else "Touch Pad: OFF") {
            touchPadEnabled = !touchPadEnabled
            btnTouchPad.text = if (touchPadEnabled) "Touch Pad: ON" else "Touch Pad: OFF"
            onToggleTouchPad(touchPadEnabled)
        }
        btnTwoFinger = makeItem(twoFingerLabel()) {
            twoFingerOrbit = !twoFingerOrbit
            btnTwoFinger.text = twoFingerLabel()
            onToggleTwoFingerOrbit(twoFingerOrbit)
        }
        btnCamSpeed = makeItem(camSpeedLabel()) {
            camSpeedLevel = (camSpeedLevel + 1) % 3
            btnCamSpeed.text = camSpeedLabel()
            onCycleCamSpeed(camSpeedLevel)
        }
        btnFps = makeItem(if (showFps) "FPS Counter: ON" else "FPS Counter: OFF") {
            showFps = !showFps
            btnFps.text = if (showFps) "FPS Counter: ON" else "FPS Counter: OFF"
            onToggleFps(showFps)
        }
        val btnHelp = makeItem("Controls & Help") {
            closeDrawer()
            onOpenHelp()
        }

        drawerView.addView(btnViewMode)
        drawerView.addView(btnPerfMode)
        drawerView.addView(btnTouchPad)
        drawerView.addView(btnTwoFinger)
        drawerView.addView(btnCamSpeed)
        drawerView.addView(btnFps)
        drawerView.addView(btnHelp)

        addView(drawerView, LayoutParams(dp(256), LayoutParams.WRAP_CONTENT).apply {
            gravity = Gravity.END or Gravity.TOP
            topMargin = dp(10)
            marginEnd = dp(36)
        })

        scheduleFade()
    }

    private fun makeItem(label: String, onClick: () -> Unit): TextView {
        return TextView(context).apply {
            text = label
            setTextColor(WwUiTokens.inkDark)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.8f)
            typeface = WwHudArtCache.serifBold
            maxLines = 1
            isSingleLine = true
            gravity = Gravity.CENTER
            // Symmetric padding matches WW4 mainmenubtn1.png (42px scrolled wrought-iron ends)
            setPadding(dp(24), dp(9), dp(24), dp(10))
            background = WwHudArtCache.PlankButtonDrawable(density)
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).apply {
                bottomMargin = dp(4)
            }
            setOnTouchListener { v, ev ->
                when (ev.actionMasked) {
                    MotionEvent.ACTION_DOWN -> v.animatePressScale(true)
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> v.animatePressScale(false)
                }
                false
            }
            setOnClickListener { onClick() }
        }
    }

    fun isExpanded(): Boolean = expanded

    fun closeDrawer() {
        if (!expanded) return
        expanded = false
        tabView.text = "‹"
        if (!ValueAnimator.areAnimatorsEnabled()) {
            drawerView.visibility = View.GONE
            scheduleFade()
            return
        }
        drawerView.animate().cancel()
        drawerView.animate()
            .alpha(0f)
            .translationX(dp(12).toFloat())
            .setDuration(140L)
            .setInterpolator(DecelerateInterpolator())
            .withEndAction {
                drawerView.visibility = View.GONE
                drawerView.translationX = 0f
                drawerView.alpha = 1f
            }
            .start()
        scheduleFade()
    }

    private fun toggleDrawer() {
        handler.removeCallbacks(fadeTabRunnable)
        tabView.animate().cancel()
        tabView.alpha = 0.98f
        backTabView.animate().cancel()
        backTabView.alpha = 0.98f
        if (expanded) {
            closeDrawer()
        } else {
            expanded = true
            tabView.text = "›"
            drawerView.visibility = View.VISIBLE
            if (ValueAnimator.areAnimatorsEnabled()) {
                drawerView.alpha = 0f
                drawerView.translationX = dp(12).toFloat()
                drawerView.animate().cancel()
                drawerView.animate()
                    .alpha(1f)
                    .translationX(0f)
                    .setDuration(160L)
                    .setInterpolator(DecelerateInterpolator())
                    .start()
            } else {
                drawerView.alpha = 1f
                drawerView.translationX = 0f
            }
        }
    }

    private fun scheduleFade() {
        handler.removeCallbacks(fadeTabRunnable)
        handler.postDelayed(fadeTabRunnable, 3500L)
    }

    override fun onDetachedFromWindow() {
        handler.removeCallbacks(fadeTabRunnable)
        super.onDetachedFromWindow()
    }
}

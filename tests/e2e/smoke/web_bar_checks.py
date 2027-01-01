"""Chromium checks for viewer control positioning."""

from typing import Any

from .web_harness import LOOPBACK_OFFER_JS


def run_bar_checks(cdp: Any, sid: str, wait_until: Any, power_requests: list[dict[str, Any]] | None = None) -> None:
    def evaluate(js):
        return cdp.evaluate(js, sid)

    def viewport(width):
        cdp.call("Emulation.setDeviceMetricsOverride", {
            "width": width, "height": 800, "deviceScaleFactor": 1, "mobile": False,
        }, sid)

    def mouse(event, x, y):
        cdp.call("Input.dispatchMouseEvent", {
            "type": event, "x": x, "y": y, "button": "left",
            "buttons": int(event != "mouseReleased"), "clickCount": 1,
        }, sid)

    def center(element):
        return evaluate(f"""(() => {{
          const r = document.getElementById('{element}').getBoundingClientRect();
          return [Math.round(r.left + r.width / 2), Math.round(r.top + r.height / 2)];
        }})()""")

    def gesture(element, dx=0, touch=False, cancel=False):
        x, y = center(element)
        if touch:
            end = "touchCancel" if cancel else "touchEnd"
            for event, points in [("touchStart", [x]), ("touchMove", [x + dx]), (end, [])]:
                cdp.call("Input.dispatchTouchEvent", {
                    "type": event, "touchPoints": [{"x": px, "y": y} for px in points],
                }, sid)
            return
        for event, px in [("mousePressed", x), ("mouseMoved", x + dx), ("mouseReleased", x + dx)]:
            mouse(event, px, y)

    def check_vertical_release():
        x, y = center("pinBarButton")
        mouse("mousePressed", x, y)
        mouse("mouseMoved", x, y + 80)
        mouse("mouseReleased", x, y + 80)
        if not evaluate("document.activeElement === stage"):
            raise RuntimeError("Vertical release left focus on the toolbar")
        wait_until(lambda: evaluate("revealBar.classList.contains('visible')"), "Toolbar did not auto-hide")
        check(0, collapsed=True)
        gesture("revealBar")
        check(0)

    def miss_mouse_release():
        x, y = evaluate("""(() => {
          const bar = document.getElementById('toolbar');
          const r = bar.getBoundingClientRect();
          return [r.left + r.width / 2, r.top + 3];
        })()""")
        evaluate("window.addEventListener('pointerup', e => e.stopImmediatePropagation(), {capture:true, once:true})")
        mouse("mousePressed", x, y)
        mouse("mouseReleased", x, y)
        return x, y

    def check_drag_start():
        x, y = miss_mouse_release()
        cdp.call("Input.dispatchMouseEvent", {"type": "mouseMoved", "x": x + 100, "y": y, "buttons": 0}, sid)
        check(0)

        mouse("mousePressed", x, y)
        mouse("mouseMoved", x, y + 60)
        evaluate("new Promise(resolve => setTimeout(resolve, 3000))")
        check(0)
        mouse("mouseMoved", x + 80, y + 60)
        mouse("mouseReleased", x + 80, y + 60)
        check(offset=80)

    def interrupt_drag(interrupt, expected):
        x, y = evaluate("""(() => {
          const r = pinBarButton.getBoundingClientRect();
          pinBarButton.addEventListener('pointerdown', e => window.barPointer = e.pointerId, {once: true});
          return [r.left + r.width / 2, r.top + r.height / 2];
        })()""")

        mouse("mousePressed", x, y)
        mouse("mouseMoved", x + 80, y)
        mouse("mouseMoved", x + 90, y)
        if not evaluate("document.getElementById('toolbar').hasPointerCapture(window.barPointer)"):
            raise RuntimeError("Toolbar did not capture pointer")
        check(offset=expected)
        evaluate(interrupt)
        mouse("mouseMoved", x + 100, y)
        if evaluate("viewer.classList.contains('bar-dragging')"):
            raise RuntimeError(f"Drag still active after {interrupt}")
        check(offset=expected)
        mouse("mouseReleased", x + 100, y)
        check(offset=expected)

    def check(side=0, collapsed=False, *, offset=None):
        state = evaluate("""(async () => {
          await new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)));
          const toolbar = document.getElementById("toolbar");
          await Promise.allSettled([toolbar, revealBar, panel].flatMap(el => el.getAnimations().map(a => a.finished)));
          const center = el => {
            const r = el.getBoundingClientRect();
            return r.left + r.width / 2 - innerWidth / 2;
          };
          const margin = Math.max(48, Math.round(innerWidth * .08));
          const limit = Math.max(0, Math.floor((innerWidth - toolbar.offsetWidth) / 2 - margin));
          return {bar: center(toolbar), pill: center(revealBar), limit,
            collapsed: revealBar.classList.contains('visible'), pinned: pinBarButton.ariaPressed,
            panel: panel.open && panel.getBoundingClientRect().left >= 0 &&
              panel.getBoundingClientRect().right <= innerWidth};
        })()""")
        expected = side * state["limit"] if offset is None else offset
        if (side and not state["limit"] or state["collapsed"] != collapsed or state["pinned"] != "false"
                or any(abs(state[k] - expected) > 0.01 for k in ("bar", "pill"))):
            raise RuntimeError(f"Expected bar offset {expected}, collapsed={collapsed}, got {state}")
        return state

    def reload_viewer():
        evaluate("window.__beforeBarReload = true")
        cdp.call("Page.reload", session_id=sid)
        wait_until(lambda: evaluate("!window.__beforeBarReload && document.getElementById('connection')?.hidden "
                                    "&& document.getElementById('screen').videoWidth > 0"),
                   "Viewer did not start loopback playback")

    def check_power_controls():
        layout = evaluate("""(() => {
          const order = [...document.querySelectorAll('#toolbar > button')].map(b => b.id);
          const xs = {
            pin: pinBarButton.getBoundingClientRect().left,
            power: powerButton.getBoundingClientRect().left,
            display: displayButton.getBoundingClientRect().left,
            full: full.getBoundingClientRect().left,
            fullVisible: !full.hidden && full.getClientRects().length > 0,
          };
          return {
            first: order.slice(0, 4),
            powerPrev: powerButton.previousElementSibling?.id,
            fullNext: full.nextElementSibling?.id,
            xs,
          };
        })()""")
        if (layout["first"] != ["pinBarButton", "powerButton", "full", "displayButton"]
                or layout["powerPrev"] != "pinBarButton" or layout["fullNext"] != "displayButton"):
            raise RuntimeError(f"Unexpected toolbar order: {layout!r}")
        xs = layout["xs"]
        if not (xs["pin"] < xs["power"] < xs["display"]
                and (not xs["fullVisible"] or xs["power"] < xs["full"] < xs["display"])):
            raise RuntimeError(f"Unexpected toolbar geometry: {layout!r}")
        requests = power_requests if power_requests is not None else []
        evaluate("powerButton.click()")
        opened = evaluate("""({
          open: powerConfirm.open,
          expanded: powerButton.getAttribute('aria-expanded'),
          focus: document.activeElement?.id,
        })""")
        if opened != {"open": True, "expanded": "true", "focus": "powerCancelButton"}:
            raise RuntimeError(f"Shutdown confirmation did not open correctly: {opened!r}")
        evaluate("powerCancelButton.click()")
        wait_until(lambda: evaluate("!powerConfirm.open && powerButton.getAttribute('aria-expanded') === 'false'"),
                   "Shutdown confirmation did not close on cancel")
        if requests:
            raise RuntimeError(f"Cancel unexpectedly requested shutdown: {requests!r}")
        evaluate("powerButton.click()")
        evaluate("powerConfirmButton.click()")
        wait_until(lambda: bool(requests), "Shutdown confirmation did not POST /api/power", timeout=5)
        if requests != [{"action": "shutdown"}]:
            raise RuntimeError(f"Unexpected shutdown request body: {requests!r}")
        if not evaluate("!powerConfirm.open && powerButton.classList.contains('armed')"):
            raise RuntimeError("Shutdown button did not enter armed state after confirmation")
        wait_until(lambda: evaluate("!powerButton.classList.contains('armed')"), "Shutdown button did not reset", timeout=4)

    script = cdp.call("Page.addScriptToEvaluateOnNewDocument", {"source": LOOPBACK_OFFER_JS}, sid)
    viewport(1440)
    reload_viewer()
    check(0)
    check_power_controls()
    check_vertical_release()
    check_drag_start()
    gesture("pinBarButton", -80)
    check(0)
    evaluate("""(() => {
      const bar = document.getElementById('toolbar');
      bar.style.width = '100%';
      bar.addEventListener('pointerdown', () => bar.style.removeProperty('width'), {capture: true, once: true});
    })()""")
    check(0)
    gesture("pinBarButton", 80)
    check(offset=80)
    gesture("pinBarButton", -80)
    check(0)
    interrupt_drag("window.dispatchEvent(new Event('blur'))", 90)
    interrupt_drag("document.getElementById('toolbar').releasePointerCapture(window.barPointer)", 180)
    reload_viewer()
    check(offset=180)
    gesture("pinBarButton", -180)
    check(0)
    cdp.call("Emulation.setTouchEmulationEnabled", {"enabled": True}, sid)
    miss_mouse_release()
    gesture("qualityButton", -80, touch=True, cancel=True)
    check(offset=-80)
    cdp.call("Emulation.setTouchEmulationEnabled", {"enabled": False}, sid)
    gesture("pinBarButton", 900)
    right = check(1)
    gesture("qualityButton")
    if not check(1)["panel"]:
        raise RuntimeError("Shifted stream panel missing or outside viewport")
    gesture("qualityButton")
    gesture("pinBarButton", 18 - right["limit"])
    check(0)
    gesture("qualityButton", -700)
    check(-1)
    gesture("stage")
    check(-1, collapsed=True)
    cdp.call("Emulation.setTouchEmulationEnabled", {"enabled": True}, sid)
    check(-1, collapsed=True)
    gesture("revealBar", 1190, touch=True)
    check(1, collapsed=True)
    cdp.call("Emulation.setTouchEmulationEnabled", {"enabled": False}, sid)
    check(1, collapsed=True)
    gesture("revealBar")
    check(1)
    viewport(320)
    if check(0)["limit"]:
        raise RuntimeError("Portrait toolbar has horizontal travel")
    gesture("qualityButton", 9)
    if not check(0)["panel"]:
        raise RuntimeError("Narrow toolbar swallowed tap")
    gesture("qualityButton")
    viewport(1200)
    check(1)
    reload_viewer()
    check(1)
    evaluate("localStorage.removeItem('egremote.barOffset')")
    cdp.call("Page.removeScriptToEvaluateOnNewDocument", script, sid)
    cdp.call("Emulation.clearDeviceMetricsOverride", session_id=sid)

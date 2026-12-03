"use strict";

const byId = (id) => document.getElementById(id);
const layerNames = ["顶层", "地", "内层", "3.3 V 与信号", "地", "底层"];
const layerButtons = [...document.querySelectorAll("[data-layer]")];
const copperImage = byId("copper-image");

function showLayer(layer) {
  layerButtons.forEach((button, index) => {
    button.setAttribute("aria-pressed", String(index === layer));
  });

  // The Gerber montage uses a grid of 874 × 690 px images.
  const left = layer % 2 === 0 ? 26 : 926;
  const top = 66 + Math.floor(layer / 2) * 756;
  copperImage.style.left = `${-(left / 874) * 100}%`;
  copperImage.style.top = `${-(top / 690) * 100}%`;
  const caption = `L${layer + 1} · ${layerNames[layer]}`;
  copperImage.alt = `最终六层 PCB · ${caption}铜图`;
  byId("layer-caption").textContent = caption;
}

for (const button of layerButtons) {
  button.addEventListener("click", () => showLayer(Number(button.dataset.layer)));
}

const dialog = byId("image-dialog");
const dialogImage = byId("dialog-image");
const imageBody = byId("dialog-body");
const zoomButton = byId("zoom-image");
let openingButton = null;

function setZoom(zoomed) {
  imageBody.classList.toggle("zoomed", zoomed);
  zoomButton.setAttribute("aria-pressed", String(zoomed));
  zoomButton.textContent = zoomed ? "适合窗口" : "原尺寸";
  imageBody.scrollTo(0, 0);
}

for (const button of document.querySelectorAll(".media-button")) {
  button.addEventListener("click", () => {
    const { image, caption } = button.dataset;
    if (typeof dialog.showModal !== "function") {
      window.open(image, "_blank", "noopener");
      return;
    }
    openingButton = button;
    byId("dialog-caption").textContent = caption;
    dialogImage.src = image;
    dialogImage.alt = caption;
    setZoom(false);
    dialog.showModal();
    byId("close-image").focus();
  });
}

byId("close-image").addEventListener("click", () => dialog.close());
zoomButton.addEventListener("click", () => setZoom(!imageBody.classList.contains("zoomed")));
dialog.addEventListener("click", (event) => {
  if (event.target === dialog) dialog.close();
});
dialog.addEventListener("close", () => openingButton?.focus({ preventScroll: true }));

const lightbox = document.querySelector(".lightbox");

if (lightbox && typeof lightbox.showModal === "function") {
  const fullImage = lightbox.querySelector("img");
  let activeLink;

  document.querySelectorAll(".figure-link").forEach(link => {
    link.addEventListener("click", event => {
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
      event.preventDefault();
      activeLink = link;
      fullImage.src = link.href;
      fullImage.alt = link.querySelector("img").alt;
      lightbox.showModal();
    });
  });

  lightbox.addEventListener("click", event => {
    if (event.target === lightbox) lightbox.close();
  });
  lightbox.addEventListener("close", () => activeLink?.focus());
}

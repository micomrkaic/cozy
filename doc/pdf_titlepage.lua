-- The books open with the logo for GitHub and the docs pane
-- (![Cozy](brand/cozy-logo.png)); in the PDFs the title page carries it
-- (doc/titlepage_*.tex), so drop the inline copy rather than print it twice.
local function is_logo(img) return img.src:match("brand/cozy%-logo%.png$") end

function Figure(f)
  local found = false
  f:walk({ Image = function(i) if is_logo(i) then found = true end end })
  if found then return {} end
end

function Para(p)
  if #p.content == 1 and p.content[1].t == "Image" and is_logo(p.content[1]) then return {} end
end

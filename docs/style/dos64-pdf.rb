# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# The asciidoctor-pdf converter of DOS64's manuals, with what its theme (dos64-theme.yml) cannot give of Open Watcom's
# look (D273): a heavy rule and a thin one over each chapter's title; and the entries of a reference, sections with the
# role "function", each on a page of its own, its name over a rule, its labels (Synopsis:, Description:, Returns:, ...)
# bold at the margin with their text beside them, and a rule closing it. Section numbers have no dot after them, "1"
# and "1.1", and a chapter's first page has no running header.

# Section numbers without a dot after the last number, as "1 C Library Overview" and "1.1 Classes of Functions".
module DOS64SectionNumbers
  def sectnum delimiter = '.', append = nil
    super delimiter, (append.nil? ? false : append)
  end
end

Asciidoctor::Section.prepend DOS64SectionNumbers

# A function's entry has its name alone, unnumbered, in its heading and in the table of contents.
Asciidoctor::Extensions.register do
  tree_processor do
    process do |doc|
      doc.find_by(context: :section) {|sect| sect.role? 'function' }.each {|sect| sect.numbered = false }
      nil
    end
  end
end

class DOS64PdfConverter < (Asciidoctor::Converter.for 'pdf')
  register_for 'pdf'

  # A chapter's first page has its rules and its title at the top, and no running header.
  def start_new_chapter chapter
    super
    @disable_running_content[:header] << page_number
  end

  # A rule across the text, @p width points thick.
  def dos64_rule width
    save_graphics_state do
      stroke_color '000000'
      line_width width
      stroke_horizontal_rule
    end
  end

  def ink_chapter_title node, title, opts = {}
    dos64_full_width do
      dos64_rule 5
      move_down 3
      dos64_rule 1
    end
    move_down 18
    super
  end

  # Across the whole text, the sections' indent included.
  def dos64_full_width(&block)
    @section_indent ? (outdent_section(&block)) : yield
  end

  def ink_general_heading node, title, opts = {}
    # A function's entry is at the margin already.
    return super unless node.role? 'function'

    super node, title, (opts.merge outdent: false)

    dos64_rule 1
    move_down 10
  end

  # A function's entry starts a page, unnumbered, at the margin rather than indented, and ends with a rule.
  def convert_section sect, opts = {}
    return super unless sect.role? 'function'

    start_new_page unless at_page_top?
    outdent_section do
      super
      move_down 4
      dos64_rule 0.5
    end
  end

  # An entry's labels are bold, not bold italic as other terms are, and end with a colon.
  def convert_dlist node
    return super unless node.style == 'horizontal' && node.role?('entry')

    node.items.each do |terms, _|
      terms.each {|term| term.text = %(#{term.text}:) unless term.text.end_with? ':' }
    end

    style = @theme.description_list_term_font_style
    @theme.description_list_term_font_style = 'bold'
    begin
      super
    ensure
      @theme.description_list_term_font_style = style
    end
  end
end
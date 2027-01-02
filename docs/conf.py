# Configuration file for the Sphinx documentation builder.
#
# For the full list of built-in configuration values, see the documentation:
# https://www.sphinx-doc.org/en/master/usage/configuration.html

# -- Project information -----------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#project-information

project = 'CppInterOp'
copyright = '2023, Vassil Vassilev'
author = 'Vassil Vassilev'
release = 'Dev'

# -- General configuration ---------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#general-configuration

extensions = []

templates_path = ['_templates']
exclude_patterns = ['_build', 'Thumbs.db', '.DS_Store']



# -- Options for HTML output -------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#options-for-html-output

html_theme = 'alabaster'

html_theme_options = {
    "github_user": "compiler-research",
    "github_repo": "CppInterOp",
    "github_banner": True,
    "fixed_sidebar": True,
}

highlight_language = "C++"

todo_include_todos = True

mathjax_path = "https://cdn.jsdelivr.net/npm/mathjax@3/es5/tex-mml-chtml.js"

# Add latex physics package
mathjax3_config = {
    "loader": {"load": ["[tex]/physics"]},
    "tex": {"packages": {"[+]": ["physics"]}},
}

import os
CPPINTEROP_ROOT = os.path.abspath('..')
html_extra_path = [CPPINTEROP_ROOT + '/build/docs/']

import subprocess
command = 'mkdir {0}/build; cd {0}/build; cmake ../ -DClang_DIR=/usr/lib/llvm-21/build/lib/cmake/clang\
         -DLLVM_DIR=/usr/lib/llvm-21/build/lib/cmake/llvm -DCPPINTEROP_ENABLE_DOXYGEN=ON\
         -DCPPINTEROP_INCLUDE_DOCS=ON'.format(CPPINTEROP_ROOT)
subprocess.call(command, shell=True)
# Generate .inc files so doxygen can find the API declarations in CppInterOp.h,
# and the error reference that ends ErrorReference.rst.
for target in ('CppInterOpTableGen', 'CppInterOpErrorDocs'):
    subprocess.call('cmake --build {0}/build --target {1}'.format(
        CPPINTEROP_ROOT, target), shell=True)
subprocess.call('doxygen {0}/build/docs/doxygen.cfg'.format(CPPINTEROP_ROOT), shell=True)

# Appended here, as ErrorReference.rst cannot name the build that made it: the
# CMake target sphinx-cppinterop passes its own, Read the Docs uses the above.
ERROR_REFERENCE = os.path.join(
    os.environ.get('CPPINTEROP_DOCS_GEN_DIR',
                   CPPINTEROP_ROOT + '/build/docs-gen'),
    'ErrorReference.rst.inc')

def append_error_reference(app, docname, source):
    if docname != 'ErrorReference':
        return
    if not os.path.exists(ERROR_REFERENCE):
        from sphinx.util import logging
        logging.getLogger(__name__).warning(
            'error reference not generated: %s', ERROR_REFERENCE)
        return
    app.env.note_dependency(ERROR_REFERENCE)
    with open(ERROR_REFERENCE) as f:
        source[0] += '\n' + f.read()

def setup(app):
    app.connect('source-read', append_error_reference)

# Third-party software in SimRacingXR

What the installer contains that others wrote, and under which licence. Checked on 2027-01-01 against the licence files in this repository. This is a list, not legal advice.

| Software | Where it is used | Licence | Licence text |
| --- | --- | --- | --- |
| Varjo OpenXR example, by Varjo Technologies Oy | The bench app is built on it (`varjo-openxr/`) | Varjo SDK License Agreement | `varjo-openxr/LICENSE.txt` |
| OpenXR headers and loader 1.1, by The Khronos Group Inc. | The layer, the launcher and the bench | Apache 2.0 (the project also offers MIT) | `varjo-openxr/vendor/OpenXR/licenses`, `varjo-openxr/vendor/OpenXRLoader/licenses` |
| GLM, by G-Truc Creation | The bench | MIT (or the Happy Bunny License) | `varjo-openxr/vendor/GLM/licenses` |
| Dear ImGui 1.91.8, by Omar Cornut and contributors | The launcher's window and the headset menu | MIT | `LICENSE.txt` in the Dear ImGui repository |
| ONNX Runtime 1.32.0, by Microsoft | The launcher, to find the wheel and the button box in a picture (`onnxruntime.dll`) | MIT, and the licences of what it contains | `onnxruntime-LICENSE.txt` and `onnxruntime-ThirdPartyNotices.txt` beside the launcher |

No trained model is in the installer. One trained with `tools/part-detector` starts from RF-DETR Nano by Roboflow (Apache 2.0); add RF-DETR to this list when a model is shipped.

Used only to test, and not in the installer: GoogleTest 1.15.2 (BSD 3-Clause), and [Tracy](https://github.com/wolfpld/tracy) 0.15.1 (BSD 3-Clause) in the separate profiling layer. Part of Windows, and not in the installer: Direct3D, DirectInput and DbgHelp.

SimRacingXR has no licence of its own yet.

## Notice the Varjo licence asks for

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES. LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
